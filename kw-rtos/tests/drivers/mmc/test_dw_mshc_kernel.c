/* The driver of the DW MSHC on the real kernel: threads of all cores use the device at the same time, the handler runs on the
 * interrupt core, and the system is suspended and resumed in the middle of it. Nothing here measures host time.
 *
 * A thread is the hardware: it lets the time of the bus go on in single microseconds, below the priority of the others.
 * 실제 커널에서 DW MSHC 드라이버를 시험한다. 모든 코어의 스레드가 동시에 장치를 쓰고 인터럽트 코어에서 핸들러가 실행되며
 * 도중에 시스템이 중단되고 재개된다. 호스트 시간은 재지 않는다. 하드웨어 역할을 하는 스레드가 다른 스레드보다 낮은 우선순위로
 * 버스 시간을 1마이크로초씩 진행시킨다. */
#include <sched.h>
#include <time.h>
#include "devicetree_generated.h"
#include "dw_fixture.h"
#include <kw/dtcfg/dw_mshc.h>
#include <kw/emmc.h>
#include "kw_sim_bus.h"
#include "kw_test_pool.h"
#include "mmc_door.h"
#include "mmcclk.h"

#define DEV    (&kw_dev_emmc)
#define USERS  4u
#define ROUNDS 60u
#define MOST   6u                   /* blocks per call / 호출당 블록 수 */
#define NAPS   12u

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static uint32_t value(const uint32_t *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void     add(uint32_t *p, uint32_t n) { (void)__atomic_add_fetch(p, n, __ATOMIC_SEQ_CST); }

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    dw_fixture_map('A', ((const struct dw_mshc_cfg *)DEV->cfg)->fifo_depth);
    dw_card.fault.busy_us = 40;
    CHECK(kw_dev_init(0) == 0);
}

static uint32_t hw_stop;
static void hardware(void *arg)
{
    (void)arg;
    while (value(&hw_stop) == 0u) {
        kw_sim_time_advance(1u);
        (void)sched_yield();            /* of the host: the other cores want the bus, too
                                         * 호스트 쪽이다. 다른 코어도 버스를 쓰려 한다. */
        kw_thread_yield();
    }
    (void)kw_sem_give(&done);
}

static uint32_t next(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 16;
}

/* Waits while the system is suspended.
 * 시스템이 중단된 동안 기다린다. */
static int again(int (*call)(uint32_t block, uint8_t *buf, uint32_t n), uint32_t block, uint8_t *buf, uint32_t n, uint32_t *naps)
{
    int r;

    while ((r = call(block, buf, n)) == KW_ENODEV) {
        (*naps)++;
        (void)kw_thread_sleep(1);
    }
    return r;
}
static int do_write(uint32_t block, uint8_t *buf, uint32_t n) { return kw_emmc_write(DEV, KW_EMMC_AREA_USER, block, buf, n); }
static int do_read(uint32_t block, uint8_t *buf, uint32_t n) { return kw_emmc_read(DEV, KW_EMMC_AREA_USER, block, buf, n); }

static uint32_t users_left = USERS, wrong_all, refused;
static uint8_t space[USERS][2][MOST * 512u + 4u] __attribute__((aligned(64)));

static void user(void *arg)
{
    const uint32_t me = (uint32_t)(uintptr_t)arg;
    uint8_t *out = space[me][0], *in = space[me][1];
    uint32_t round, i, n, off, block, seed = 11u * me + 1u, wrong = 0u, naps = 0u;

    for (round = 0; round < ROUNDS; round++) {
        n = 1u + next(&seed) % MOST;
        off = next(&seed) % 4u;                         /* 0: the internal DMA, where it is on
                                                         * 0이면 내부 DMA가 켜진 곳에서 이를 쓴다. */
        block = 1000u * (me + 1u) + next(&seed) % 40u;
        for (i = 0; i < 512u * n; i++) {
            out[off + i] = (uint8_t)(next(&seed) >> 3);
            in[off + i] = 0;
        }
        wrong += again(do_write, block, out + off, n, &naps) != KW_OK;
        wrong += again(do_read, block, in + off, n, &naps) != KW_OK;
        wrong += memcmp(out + off, in + off, 512u * n) != 0;
    }
    add(&wrong_all, wrong);
    add(&refused, naps);
    (void)__atomic_sub_fetch(&users_left, 1u, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

static uint32_t suspends;
static void sleeper(void *arg)
{
    uint32_t wrong = 0u;

    (void)arg;
    while (suspends < NAPS && value(&users_left) != 0u) {
        (void)kw_thread_sleep(5);
        wrong += kw_pm_suspend() != KW_OK;              /* waits for the transfer that runs
                                                         * 진행 중인 전송이 끝나기를 기다린다. */
        wrong += mmcclk_on[0] != 0 || mmcclk_on[1] != 0 || dw_hw.data != 0u || dw_mshc_model_hz(&dw_hw) != 0u;
        wrong += kw_pm_resume() != KW_OK;
        suspends++;
    }
    add(&wrong_all, wrong);
    (void)kw_sem_give(&done);
}

static void test_threads(void)
{
    const uint32_t live = (((const struct dw_mshc_cfg *)DEV->cfg)->flags & DW_MSHC_F_INTERNAL_DMA) != 0u ? 1u : 0u;
    uint32_t i;

    spawn("hardware", hardware, NULL, 14, KW_CORE(NCORES - 1));
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(DEV) && (DEV->state->flags & KW_DEV_F_IRQ) != 0u);
    for (i = 0; i < USERS; i++)
        spawn("user", user, (void *)(uintptr_t)i, 12, KW_CORE(i % NCORES));
    spawn("sleeper", sleeper, NULL, 11, KW_CORE(0));
    wait_done((int)USERS + 1);
    CHECK(wrong_all == 0u && suspends != 0u);
    CHECK(mmcclk_on[0] == 1 && mmcclk_on[1] == 1 && kw_sim_dma_live() == live);
    CHECK(live == 0u || dw_hw.dma_blocks != 0u);
    __atomic_store_n(&hw_stop, 1u, __ATOMIC_SEQ_CST);
    wait_done(1);
    if (kw_sim_violations != 0u)
        printf("  violation: %s\n", kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && emmc_card_violations(&dw_card) == 0u && kw_drv_irq_missed == 0u);
    printf("  %u suspends, %u calls refused\n", (unsigned)suspends, (unsigned)refused);
}

#if NCORES > 1
/* A request whose time runs out while the handler, on another core, works on it: the thread must not come back before the handler
 * is through, since the request lies on its stack. The steps are forced, one after the other:
 *   1. the wait of `late` is over and it looks at the hardware for the last time: nothing has happened. Only now the command
 *      ends, and the thread `gate`, more urgent and on the same core, keeps `late` from its next step;
 *   2. the handler takes the spinlock, reads the cause and the request, and stops at its next register access;
 *   3. `gate` lets `late` go on: to the spinlock, or, in a driver without it, to the registers.
 * 다른 코어의 핸들러가 요청을 처리하는 도중 시간 한도가 끝난다. 요청이 스레드의 스택에 있으므로 핸들러가 끝나기 전에 스레드가
 * 복귀하면 안 된다. 다음 순서로 강제 진행한다. 1. `late`의 대기가 끝나고 하드웨어를 마지막으로 볼 때까지 아무 일도 없었다.
 * 그제야 명령이 끝나고 같은 코어의 우선순위가 더 높은 스레드 `gate`가 `late`의 다음 진행을 막는다. 2. 핸들러가 스핀락을 잡고
 * 원인과 요청을 읽은 뒤 다음 레지스터 접근에서 멈춘다. 3. `gate`가 `late`를 진행시킨다. 스핀락까지 가거나 스핀락이 없는
 * 드라이버에서는 레지스터까지 간다. */
#define HOLD_MS 100u                /* the handler waits so long for the wrong step: that is what a good driver costs
                                     * 핸들러는 잘못된 단계가 오기를 이만큼 기다린다. 정상 드라이버에서는 이 시간이 든다. */
static kw_thread_t *late_thread;
static kw_sem_t last_look;
static uint32_t held, passed, through;          /* step 2 is reached; the wrong step was made; the handler goes on
                                                 * 2단계 도달, 잘못된 단계 실행, 핸들러 진행을 나타낸다. */
static int late_result;

static void steps(void *arg, uintptr_t addr, uint32_t width, uint32_t val, int is_write)
{
    const uint32_t off = (uint32_t)(addr - KW_DT_EMMC_REG_BASE);
    const struct timespec ms = { 0, 1000000 };
    uint32_t i;

    (void)arg; (void)width; (void)val;
    if (kw_is_in_isr()) {
        if (off != 0x44u || !is_write || value(&held) != 0u)
            return;
        __atomic_store_n(&held, 1u, __ATOMIC_SEQ_CST);
        for (i = 0; i < HOLD_MS && value(&passed) == 0u; i++)
            (void)nanosleep(&ms, NULL);
        __atomic_store_n(&through, 1u, __ATOMIC_SEQ_CST);
    } else if (kw_thread_self() == late_thread) {
        if (off == 0x40u && !is_write && value(&held) == 0u) {
            kw_sim_time_advance(dw_hw.cmd_us);
            (void)kw_sem_give(&last_look);
        } else if (value(&held) != 0u && value(&through) == 0u) {
            __atomic_store_n(&passed, 1u, __ATOMIC_SEQ_CST);
        }
    }
}

static void gate(void *arg)
{
    const struct timespec ms = { 0, 1000000 };
    uint32_t i;

    (void)arg;
    (void)kw_sem_take(&last_look, KW_FOREVER);
    for (i = 0; i < 10000u && value(&held) == 0u; i++)
        (void)nanosleep(&ms, NULL);
    (void)kw_sem_give(&done);
}

static void late(void *arg)
{
    struct kw_mmc_req req = { .arg = 0x00010000u, .opcode = 13, .flags = KW_MMC_RSP_R1 };

    (void)arg;
    late_thread = kw_thread_self();
    if (kw_mmc_host_lock(DEV) == KW_OK) {
        kw_sim_watch(steps, NULL);
        late_result = door_request(DEV, &req);
        kw_sim_watch(NULL, NULL);
        kw_mmc_host_unlock(DEV);
    }
    (void)kw_sem_give(&done);
}

static void test_late_handler(void)
{
    const uint32_t before = dw_hw.cmd_us;
    uint32_t status = 0;

    kw_sem_init(&last_look, 0, 1);
    dw_hw.cmd_us = 5000000u;                            /* the limit of a command is 10 ms / 명령의 시간 한도는 10 ms다. */
    spawn("gate", gate, NULL, 10, KW_CORE(1));
    spawn("late", late, NULL, 12, KW_CORE(1));
    wait_done(2);
    dw_hw.cmd_us = before;
    CHECK(held == 1u && through == 1u && passed == 0u && late_result == KW_ETIMEOUT);
    CHECK(kw_emmc_get_status(DEV, &status) == KW_OK && (status & 0x1F00u) == 0x900u);
    CHECK(kw_sim_violations == 0u && emmc_card_violations(&dw_card) == 0u);
}
#endif

KW_TESTS_BEGIN
    KW_TEST(test_threads)
#if NCORES > 1
    KW_TEST(test_late_handler)
#endif
KW_TESTS_END
