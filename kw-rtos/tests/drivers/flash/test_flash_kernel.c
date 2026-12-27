/* Host test of classes spi and flash on the REAL kernel: several threads on several simulated cores, two chips on one bus,
 * suspend in the middle. The clock of the chips moves with the ticks. Nothing here measures host time.
 * 실제 커널에서 spi와 flash 클래스를 호스트로 테스트한다. 여러 모의 코어에서 여러 스레드를 쓰고 한 버스에 칩 두 개를 연결하며
 * 도중에 일시 중단한다. 칩의 클록은 틱에 맞춰 진행한다. 호스트 시간은 측정하지 않는다. */
#include "kw_test_pool.h"
#include <kw/guard.h>
#include "devicetree_generated.h"
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>
#include "kw_sim_bus.h"
#include "nor_chip_model.h"
#include "spi_plain_model.h"
#include "spi_world.h"

#define TICK_US (1000000u / KW_CFG_TICK_HZ)

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static struct nor_chip hw0, hw1, hw2, hw3;
static struct spi_plain plain;                               /* a third device on the bus of the first two chips
                                                              * 앞의 두 칩과 같은 버스에 연결된 세 번째 장치 */
static uint8_t array0[1 << 22], array1[1 << 18], array2[1 << 22], array3[1 << 23];
static struct kw_sim_env env;
/* The chips' clock. A model runs inside the simulated bus and cannot ask the kernel for the time.
 * 칩의 클록이다. 모델은 모의 버스 안에서 실행되므로 커널에 시간을 요청할 수 없다. */
static uint64_t chip_us;
static uint64_t now(void *host) { (void)host; return __atomic_load_n(&chip_us, __ATOMIC_SEQ_CST); }
static kw_timer_t clock_timer;
static void clock_tick(void *arg) { (void)arg; (void)__atomic_add_fetch(&chip_us, TICK_US, __ATOMIC_SEQ_CST); }

static int  get(const int *p)       { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v)      { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static void count(int *p)           { (void)__atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static void sleep_until(const int *p, int n)
{
    uint32_t left = 20000;

    while (get(p) < n && left-- != 0u)
        (void)kw_thread_sleep(1);
    CHECK(get(p) >= n);
}

static void chip(struct nor_chip *c, const char *name, uint8_t *array, uint32_t bus, uint32_t cs)
{
    const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(name) }, .link = { array } };

    nor_chip_init(c, &env, &cfg);
    c->t_64k = 20000;
    c->t_4k = 5000;
    c->t_w = 2000;
    spi_world_attach(bus, cs, &c->pins);
}

void kw_test_boot(void)
{
    kw_guard_all_open = 1;                      /* boot slots are closed for writing: tests/subsys/storage/test_storage_guard.c
                                                 * 부팅 slot은 쓰기가 금지된다. tests/subsys/storage/test_storage_guard.c를
                                                 * 참고한다. */
    kw_sim_bus_reset();
    env = kw_sim_host_env;
    env.now_us = now;
    spi_world_map(&env);
    chip(&hw0, "W25Q32JV", array0, 0, 0);
    chip(&hw1, "old-256K", array1, 0, 1);
    chip(&hw2, "MX25L3233F", array2, 1, 0);
    chip(&hw3, "GD25Q64H", array3, 3, 0);
    spi_plain_init(&plain, (const uint8_t[8]){ 0xFF, 0xEF, 0x30, 0x12 });
    spi_world_attach(0, 2, &plain.pins);
    CHECK(kw_dev_init(0) == 0);
}

static void test_probe(void)
{
    kw_timer_init(&clock_timer, clock_tick, NULL);
    CHECK(kw_timer_start(&clock_timer, 1, 1) == KW_OK);
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_nor0) && kw_dev_is_ready(&kw_dev_nor1) && kw_dev_is_ready(&kw_dev_nor3));
}

/* ---- a long erase and everybody else ---------------------------------------------------------------------------
 * 오래 걸리는 지우기와 나머지 호출자 */
#define PIECES 24
static int erase_result, erasing, stop, reads, reads2, wrong;

static void eraser(void *arg)
{
    (void)arg;
    set(&erasing, 1);
    erase_result = kw_flash_erase(&kw_dev_nor0, 0x100000u, PIECES * 0x10000u);
    set(&erasing, 0);
    kw_sem_give(&done);
}
static void reader(void *arg)               /* of a place that nobody writes; arg: the device
                                             * 아무도 쓰지 않는 위치를 읽는다. arg는 장치다. */
{
    const struct kw_device *dev = arg;
    uint8_t b[16];
    uint32_t i, ok;
    int r;

    while (!get(&stop)) {
        r = kw_flash_read(dev, 0x2000u, b, sizeof b);
        for (ok = 0, i = 0; i < sizeof b; i++)
            ok += b[i] == (uint8_t)(0x30u + i);
        if (r != KW_OK || ok != sizeof b)
            count(&wrong);
        if (get(&erasing))
            count(dev == &kw_dev_nor0 ? &reads : &reads2);
        (void)kw_thread_sleep(1);
    }
    kw_sem_give(&done);
}

static void begin(void)
{
    uint32_t i;

    for (i = 0; i < 16u; i++)
        array0[0x2000u + i] = array1[0x2000u + i] = (uint8_t)(0x30u + i);
    memset(array0 + 0x100000u, 0x55, PIECES * 0x10000u);
    set(&stop, 0);                                          /* all less urgent than this thread: it gets the bus next
                                                             * 모두 이 스레드보다 우선순위가 낮아 다음 버스 사용자는 이
                                                             * 스레드다. */
    set(&erase_result, 1);
    reads = reads2 = wrong = 0;
    spawn("reader", reader, (void *)(uintptr_t)&kw_dev_nor0, 11, KW_AFFINITY_ANY);
    spawn("reader2", reader, (void *)(uintptr_t)&kw_dev_nor1, 11, KW_AFFINITY_ANY);
    spawn("eraser", eraser, NULL, 12, KW_AFFINITY_ANY);
    sleep_until(&erasing, 1);
}
static uint32_t erased(void)                /* pieces, from the start / 시작부터 센 조각 수 */
{
    uint32_t n = 0;

    while (n < PIECES && array0[0x100000u + n * 0x10000u] == 0xFF)
        n++;
    return n;
}

static void test_shared_bus(void)
{
    begin();
    wait_done(1);                                           /* the eraser / 지우기 스레드 */
    set(&stop, 1);
    wait_done(2);
    CHECK(erase_result == KW_OK && erased() == PIECES && wrong == 0);
    CHECK(reads >= 2 && reads2 >= 2);                       /* between two commands of the erase / 지우기 명령 두 개 사이 */
    CHECK(kw_sim_violations == 0u && hw0.violations == 0u);
}

static void test_protected_meanwhile(void)
{
    struct kw_flash_range r = { 0x200000u, 0x200000u };
    uint32_t n;

    begin();
    sleep_until(&reads, 2);
    CHECK(kw_flash_protect(&kw_dev_nor0, &r, KW_FLASH_PROT_VOLATILE) == KW_OK);
    wait_done(1);
    set(&stop, 1);
    wait_done(2);
    n = erased();
    CHECK(erase_result == KW_EPROT && n == 16u && array0[0x200000u] == 0x55 && wrong == 0);       /* it stops at the first protected piece
         * 처음 보호된 조각에서 멈춘다. */
    r.len = 0;
    CHECK(kw_flash_protect(&kw_dev_nor0, &r, KW_FLASH_PROT_VOLATILE) == KW_OK && kw_sim_violations == 0u);
}

static void test_suspend(void)
{
    uint8_t b[4];
    uint32_t n;

    begin();
    sleep_until(&reads, 2);
    CHECK(kw_pm_suspend() == KW_OK);                        /* returns when the piece that runs has ended
                                                             * 진행 중인 조각이 끝나면 반환한다. */
    CHECK(!nor_chip_busy(&hw0) && kw_flash_read(&kw_dev_nor0, 0u, b, 4u) == KW_ENODEV);
    wait_done(1);
    set(&stop, 1);
    wait_done(2);
    n = erased();
    CHECK(erase_result == KW_ENODEV && n < PIECES && array0[0x100000u + n * 0x10000u + 0xFFFFu] == 0x55);
    CHECK(kw_pm_resume() == 0 && kw_flash_read(&kw_dev_nor0, 0x2000u, b, 4u) == KW_OK && b[0] == 0x30 && kw_sim_violations == 0u);
}

/* ---- a locked sequence of class spi -----------------------------------------------------------------------------
 * 잠금을 유지한 spi 클래스의 연속 작업 */
static const struct kw_spi_config conf = { 10000000u, KW_SPI_MODE_0, 8u, 2u, 0u };
static int step, other_at, suspended_at, locked;

static void other(void *arg)
{
    const struct kw_spi_mem_op op = { .opcode = 0x9F, .data = arg, .len = 3u };

    sleep_until(&locked, 1);
    CHECK(kw_spi_mem(&kw_dev_spi0, &conf, &op) == KW_OK);
    set(&other_at, get(&step));
    kw_sem_give(&done);
}
static void suspender(void *arg)
{
    (void)arg;
    sleep_until(&locked, 1);
    CHECK(kw_pm_suspend() == KW_OK);
    set(&suspended_at, get(&step));
    kw_sem_give(&done);
}
static void sequence(void)
{
    uint8_t id[4];
    const uint8_t op = 0x9F;
    const struct kw_spi_buf bufs[2] = { { &op, NULL, 1u }, { NULL, id, 3u } };
    int i;

    step = other_at = suspended_at = 0;
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);
    set(&locked, 1);
    for (i = 1; i <= 3; i++) {
        (void)kw_thread_sleep(5);
        CHECK(kw_spi_transfer_held(&kw_dev_spi0, &conf, bufs, 2u) == KW_OK && id[0] == 0xEF && id[2] == 0x12);
        set(&step, i);
    }
    kw_spi_unlock(&kw_dev_spi0);
    wait_done(1);
    set(&locked, 0);
}
static void test_locked_sequence(void)
{
    static uint8_t id[4];

    spawn("other", other, id, 5, KW_AFFINITY_ANY);
    sequence();
    CHECK(other_at == 3 && id[0] == 0xEF);
    spawn("suspender", suspender, NULL, 5, KW_AFFINITY_ANY);
    sequence();                                             /* no transfer of it is cut off by the suspend
                                                             * 일시 중단 때문에 도중에 끊기는 전송이 없다. */
    CHECK(suspended_at == 3 && kw_spi_lock(&kw_dev_spi0) == KW_ENODEV);
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(&kw_dev_nor0) && kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    CHECK(kw_timer_stop(&clock_timer) == KW_OK);
}

/* A thread that waits for the bus while the controller is being suspended: it gets the lock when suspend() has switched the
 * controller off, and must not get the bus.
 * 컨트롤러가 일시 중단되는 동안 버스를 기다리는 스레드다. suspend()가 컨트롤러를 끈 뒤 잠금을 얻더라도 버스를 사용하면 안
 * 된다. */
static int waiter_result;
static void waiter(void *arg)
{
    int r = kw_spi_lock(&kw_dev_spi0);

    (void)arg;
    if (r == KW_OK)
        kw_spi_unlock(&kw_dev_spi0);
    set(&waiter_result, r);
    kw_sem_give(&done);
}
static void test_lock_of_a_leaving_bus(void)
{
    kw_thread_t *t;
    uint32_t left = 20000;

    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);
    set(&waiter_result, 1);
    t = spawn("waiter", waiter, NULL, 5, KW_AFFINITY_ANY);
    while (kw_thread_state(t) != KW_THREAD_BLOCKED && left-- != 0u)
        (void)kw_thread_sleep(1);
    CHECK(kw_thread_state(t) == KW_THREAD_BLOCKED);
    kw_dev_spi0.state->state = KW_DEV_STOPPING;             /* as kw_pm_suspend() does before it calls suspend()
                                                             * kw_pm_suspend()가 suspend()를 호출하기 전에 하는 작업과 같다. */
    kw_spi_unlock(&kw_dev_spi0);
    wait_done(1);
    CHECK(get(&waiter_result) == KW_ENODEV);
    kw_dev_spi0.state->state = KW_DEV_READY;
    CHECK(kw_spi_lock(&kw_dev_spi0) == KW_OK);              /* and it has given the lock back / 잠금도 반납했다. */
    kw_spi_unlock(&kw_dev_spi0);
}

KW_TESTS_BEGIN
    KW_TEST(test_probe)
    KW_TEST(test_shared_bus)
    KW_TEST(test_protected_meanwhile)
    KW_TEST(test_suspend)
    KW_TEST(test_lock_of_a_leaving_bus)
    KW_TEST(test_locked_sequence)
KW_TESTS_END
