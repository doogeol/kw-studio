/* Host test of class i2c on the REAL kernel, with one and with several simulated cores: the common cases, where threads
 * sleep and interrupts wake them, and what needs several threads. Time of the hardware moves with the ticks.
 * 시뮬레이션 코어 하나와 여러 개로 실제 커널에서 i2c 클래스를 호스트 테스트한다. 스레드가 잠들고 인터럽트가 깨우는 공통
 * 케이스와 여러 스레드가 필요한 경우를 다룬다. 하드웨어 시간은 틱에 따라 흐른다. */
#include <unistd.h>
#include "i2c_world.h"
#include "kw_sim.h"
#include "late_entry.h"

#define ROUNDS 500

void world_step(void) { (void)kw_thread_sleep(1); }

/* Shared between threads.
 * 스레드 간에 공유한다. */
static int  get(const int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static int  add(int *p) { return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }

/* Waits, tick by tick, until the condition holds.
 * 조건이 충족될 때까지 한 틱씩 기다린다. */
#define UNTIL(cond) do { \
        uint32_t left_ = 20000; \
        while (!(cond) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)

/* The module loader: every caller of this test is firmware.
 * 모듈 로더에서 이 테스트의 모든 호출자는 펌웨어다. */
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    world_power_on();
}

static void test_probe(void)
{
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(BUS));
    CHECK((BUS->state->flags & KW_DEV_F_IRQ) != 0u);
}

/* ---- a bus that is not there yet ---------------------------------------------------------------------------
 * 아직 없는 버스 */
static int wrong;

/* Its data is zeroed memory without a mutex: two threads that met there would make the kernel follow a NULL list.
 * 장치 데이터는 mutex 없이 0으로 채운 메모리다. 두 스레드가 여기서 만나면 커널이 NULL 목록을 따라가게 된다. */
static void knock(void *arg)
{
    uint8_t b = 0;
    int i;

    (void)arg;
    for (i = 0; i < 1000; i++)
        if (kw_i2c_write(BASIC, 1, &b, 1) != KW_ENODEV || kw_i2c_lock(BASIC) != KW_ENODEV)
            (void)add(&wrong);
    (void)kw_sem_give(&done);
}

static void test_never_bound(void)
{
    spawn("knock0", knock, NULL, 10, KW_CORE(0));
    spawn("knock1", knock, NULL, 10, KW_CORE(NCORES - 1));
    wait_done(2);
    CHECK(get(&wrong) == 0);
}

static void test_cases(void)
{
    CHECK(kw_drv_irq_missed == 0u);
    i2c_cases();
}

/* ---- several threads ----------------------------------------------------------------------------------------------
 * 여러 스레드 */
static void reader(void *arg)
{
    uint8_t reg = (uint8_t)(0x10u + (uintptr_t)arg), v;
    int i;

    for (i = 0; i < ROUNDS; i++) {
        v = 0;
        if (kw_i2c_write_read(BUS, ADDR, &reg, 1, &v, 1) != KW_OK || v != reg + 0x90u)
            (void)add(&wrong);
    }
    (void)kw_sem_give(&done);
}

static void test_two_threads(void)
{
    world_fresh();
    spawn("reader0", reader, (void *)0, 10, KW_CORE(0));
    spawn("reader1", reader, (void *)1, 10, KW_CORE(NCORES - 1));
    wait_done(2);
    CHECK(get(&wrong) == 0 && i2c0_data()->bus.lock.owner == NULL);
}

static int in_line;
static void second(void *arg)
{
    (void)arg;
    CHECK(kw_i2c_write(BUS, ADDR, "\x55\x66", 2) == KW_OK);
    set(&in_line, 0);
    (void)kw_sem_give(&done);
}

/* A sequence under kw_i2c_lock() is not entered by anybody else.
 * kw_i2c_lock()으로 보호하는 작업 순서에는 다른 쪽이 끼어들지 않는다. */
static void test_lock(void)
{
    kw_thread_t *t;
    uint8_t v = 0xFF;

    world_fresh();
    CHECK(kw_i2c_lock(BUS) == KW_OK);
    CHECK(kw_i2c_write(BUS, ADDR, "\x55\x11", 2) == KW_OK);
    set(&in_line, 1);
    t = spawn("second", second, NULL, 8, KW_CORE(NCORES - 1));
    UNTIL(kw_thread_state(t) == KW_THREAD_BLOCKED);
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x55", 1, &v, 1) == KW_OK && v == 0x11 && get(&in_line) == 1);
    kw_i2c_unlock(BUS);
    wait_done(1);
    CHECK(chip.reg[0x55] == 0x66);
}

/* ---- power management under load --------------------------------------------------------------------------------------
 * 부하가 걸린 상태의 전원 관리 */
static int stop_load, moved;
static void load(void *arg)
{
    uint8_t v;
    int r;

    (void)arg;
    while (!get(&stop_load)) {
        v = 0;
        r = kw_i2c_write_read(BUS, ADDR, "\x13", 1, &v, 1);
        if (r == KW_OK && v == 0xA3)
            (void)add(&moved);
        else if (r == KW_ENODEV)
            (void)kw_thread_sleep(1);       /* a refused call reaches no point at which this port switches threads
                                             * 거부된 호출은 이 포트에서 스레드를 전환하는 지점까지 가지 않는다. */
        else
            (void)add(&wrong);
    }
    (void)kw_sem_give(&done);
}

static void test_suspend_under_load(void)
{
    int i;

    world_fresh();
    spawn("load0", load, NULL, 12, KW_CORE(0));
    spawn("load1", load, NULL, 12, KW_CORE(NCORES - 1));
    for (i = 0; i < 40; i++) {
        (void)kw_thread_sleep(3);
        CHECK(kw_pm_suspend() == KW_OK && simclk_on[BUS_CLOCK] == 0);
        (void)kw_thread_sleep(2);
        CHECK(kw_pm_resume() == 0);
    }
    set(&stop_load, 1);
    wait_done(2);
    CHECK(get(&wrong) == 0 && get(&moved) > 0 && clockless == 0u);
}

/* ---- a target that comes and goes while the other controller talks ------------------------------------------------------
 * 상대 컨트롤러가 통신하는 동안 타깃을 등록하고 해제하는 경우 */
static int registered, late, events;
static int coming(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    uint32_t i;

    (void)arg; (void)event; (void)x;
    if (!get(&registered))
        (void)add(&late);
    for (i = 0; i < 2000u; i++)         /* long enough for the other core to be somewhere else
                                         * 다른 코어가 다른 위치로 갈 만큼 긴 시간 */
        (void)get(&registered);
    if (!get(&registered))
        (void)add(&late);
    (void)add(&events);
    return KW_I2C_T_ACK;
}
static const struct kw_i2c_target coming_target = { .fn = coming, .addr = OWN };

static void comes_and_goes(void *arg)
{
    int i;

    (void)arg;
    for (i = 0; i < 300; i++) {
        set(&registered, 1);
        CHECK(kw_i2c_target_register(BUS, &coming_target) == KW_OK);
        (void)kw_thread_sleep(1u + (uint32_t)i % 3u);
        CHECK(kw_i2c_target_unregister(BUS, &coming_target) == KW_OK);
        set(&registered, 0);
    }
    set(&stop_load, 2);
    (void)kw_sem_give(&done);
}

static void test_target_comes_and_goes(void)
{
    world_fresh();
    spawn("target", comes_and_goes, NULL, 9, KW_CORE(NCORES - 1));
    while (get(&stop_load) != 2) {
        (void)other_start(OWN, 0);
        (void)other_write(1);
        (void)other_write(2);
        other_stop();
    }
    wait_done(1);
    CHECK(get(&late) == 0 && get(&events) > 0 && BUS->state->refs == 0u);
}

/* ---- a handler that comes late ------------------------------------------------------------------------------------------
 * 늦게 오는 핸들러 */
static int late_armed, late_state;          /* 1: a handler stands in front of its lock; 2: it goes on, and the clock is off
                                             * 1이면 핸들러가 잠금 직전에 멈춰 있다. 2이면 계속 진행하며 클록은 꺼져 있다. */
void late_entry(void)
{
    uint32_t i;

    if (!get(&late_armed) || !kw_is_in_isr())
        return;
    set(&late_armed, 0);
    set(&late_state, 1);
    for (i = 0; i < 20000u && __atomic_load_n(&simclk_on[BUS_CLOCK], __ATOMIC_SEQ_CST) > 0; i++)
        usleep(100);
    set(&late_state, i < 20000u ? 2 : 3);
}

/* The handler of the bus has been entered and stands in front of its lock when another core suspends the system: it gets the
 * lock when the block has no clock any more. No tick comes meanwhile, so this thread looks by itself.
 * 버스 핸들러가 진입해 잠금 직전에 서 있을 때 다른 코어가 시스템을 중단한다. 블록의 클록이 꺼진 뒤에야 핸들러가 잠금을 잡는다.
 * 그사이에 틱이 오지 않아 이 스레드가 직접 확인한다. */
static void suspend_past_the_handler(void)
{
    uint32_t i;

    for (i = 0; i < 20000u && get(&late_state) != 1; i++)
        usleep(100);
    CHECK(get(&late_state) == 1);
    CHECK(kw_pm_suspend() == KW_OK);
    CHECK(get(&late_state) == 2 && clockless == 0u);
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(BUS));
}

static void test_late_handler(void)
{
    static struct recorder r;

    if (NCORES < 2)
        return;
    world_fresh();
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(1)) == KW_OK);
    /* A target that is unregistered in the middle of an exchange: the STOP still comes.
     * 교환 중 타깃 등록을 해제해도 STOP은 온다. */
    recorder_init(&r, OWN);
    CHECK(kw_i2c_target_register(BUS, &r.tgt) == KW_OK && other_start(OWN, 0) == 1);
    CHECK(kw_i2c_target_unregister(BUS, &r.tgt) == KW_OK);
    set(&late_state, 0);
    set(&late_armed, 1);
    other_begin(XI2C_EXT_STOP, 0);
    suspend_past_the_handler();
    CHECK(other_wait() == 0);
    /* One that stays and may wake the system: the address waits for the resume.
     * 유지되며 시스템을 깨울 수 있는 타깃은 재개할 때까지 주소를 기다리게 한다. */
    r.tgt.flags |= KW_I2C_TGT_WAKE;
    CHECK(kw_i2c_target_register(BUS, &r.tgt) == KW_OK);
    set(&late_state, 0);
    set(&late_armed, 1);
    other_begin(XI2C_EXT_START, OWN << 1);
    suspend_past_the_handler();
    CHECK(other_wait() == 1);
    other_stop();
    CHECK(kw_i2c_target_unregister(BUS, &r.tgt) == KW_OK && clockless == 0u);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

static void test_nothing_left(void)
{
    if (kw_sim_violations != 0u || kw_drv_irq_missed != 0u || kw_irq_spurious != 0u)
        printf("missed %u, spurious %u; violation: %s\n", (unsigned)kw_drv_irq_missed, (unsigned)kw_irq_spurious,
               kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && kw_drv_irq_missed == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_probe)
    KW_TEST(test_never_bound)
    KW_TEST(test_cases)
    KW_TEST(test_two_threads)
    KW_TEST(test_lock)
    KW_TEST(test_suspend_under_load)
    KW_TEST(test_target_comes_and_goes)
    KW_TEST(test_late_handler)
    KW_TEST(test_nothing_left)
KW_TESTS_END
