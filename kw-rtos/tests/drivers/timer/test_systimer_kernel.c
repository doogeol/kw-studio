/* Host test: the tickless kernel with its time from a timer device (drivers/timer/timer_sys.c), several cores. What the
 * kernel suites, which run on the same clock, do not look at: where the clock is started, readers against writers, alarms.
 * 여러 코어에서 타이머 장치(drivers/timer/timer_sys.c)로 시간을 얻는 틱리스 커널을 호스트로 테스트한다. 같은 클록으로 실행되는
 * 커널 테스트에서 다루지 않는 클록 시작 지점과 읽기·쓰기 경합, 알람을 검사한다. */
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_test_pool.h"
#include "timer/xtimer.h"
#include "xtimer_model.h"
#include <kw/dtcfg/xtimer.h>
#include <kw/kw_arch.h>
#include <kw/systimer.h>

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

static struct xtimer_model hw;
static uint32_t starts, early_alarms, early_core0, early_ticks, errors, reads, late, fired;
static uint64_t latest;

/* kw_soc_clock_start() of this image.
 * 이 이미지의 kw_soc_clock_start() */
void KW_SIM_CLOCK_START(void)
{
    (void)__atomic_add_fetch(&starts, 1u, __ATOMIC_SEQ_CST);
    kw_systimer_start();
}

/* Every access of the timer until the first core schedules: the one that sets the alarm belongs to the start.
 * 첫 코어가 스케줄링하기 전까지 타이머에 접근한 모든 기록이다. 알람을 설정하는 접근은 시작 절차에 속한다. */
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value;
    if (kw_cores_online() == 0u && is_write && addr == KW_DT_ST0_REG_BASE + XTIMER_CMP) {
        early_alarms++;
        early_core0 += kw_core_id() == 0u;
    }
}

void kw_test_boot(void)
{
    static const struct kw_sim_region r = { KW_DT_ST0_REG_BASE, KW_DT_ST0_REG_SIZE, &xtimer_model_ops, &hw, "st0" };
    const struct xtimer_cfg *cfg = kw_dev_st0.cfg;
    struct kw_sim_model_cfg wires = { .irq = { KW_DT_ST0_IRQ }, .param = { 0xFFFFF000u, cfg->res.clk.id } };

    kw_sim_bus_reset();
    xtimer_model_init(&hw, &kw_sim_host_env, &wires);
    CHECK(kw_sim_bus_map(&r) == KW_OK && kw_dev_init(0) == 0);
    kw_sim_watch(watch, NULL);
    early_ticks = (uint32_t)kw_systimer_ticks();
#if KW_CFG_NUM_CORES > 1
    (void)kw_arch_start_secondaries();          /* they reach kw_kernel_start() before core 0 does
                                                 * 코어 0보다 먼저 kw_kernel_start()에 도달한다. */
#endif
}

static void test_start(void)
{
    uint64_t t;

    kw_sim_watch(NULL, NULL);
    CHECK(early_alarms == 1u && early_core0 == 1u && early_ticks == 0u);
    t = kw_systimer_ticks();
    CHECK(kw_thread_sleep(20) == KW_OK && kw_systimer_ticks() >= t + 20u);
    while (kw_cores_online() != (1u << NCORES) - 1u)            /* a core goes online behind the place of the start
                                                                 * 시작 지점을 지난 뒤 코어 하나가 활성화된다. */
        (void)kw_thread_sleep(1);
    CHECK(__atomic_load_n(&starts, __ATOMIC_SEQ_CST) == 1u);
}

/* One core lets the time pass, a tick at a time, and sets an alarm in each: it moves the epoch of the clock again and again.
 * No reader on another core is ever behind a time that somebody has seen before it asked.
 * 한 코어가 시간을 한 틱씩 진행하고 매 틱에 알람을 설정해 클록의 기준 시각을 계속 옮긴다. 다른 코어가 읽은 시간이 읽기 요청
 * 전에 누군가 이미 확인한 시간보다 이르면 안 된다. */
#define READS   350000u
static uint32_t epochs, readers;

static void reader(void *arg)
{
    uint32_t i, wrong = 0;

    (void)arg;
    for (i = 0; i < READS || __atomic_load_n(&epochs, __ATOMIC_SEQ_CST) < 1000u; i++) {
        uint64_t seen = __atomic_load_n(&latest, __ATOMIC_SEQ_CST), t = kw_systimer_ticks(), old = seen;

        wrong += t < seen;
        while (old < t && !__atomic_compare_exchange_n(&latest, &old, t, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            ;
        if (NCORES < 4 && (i & 255u) == 0u)
            kw_thread_yield();
    }
    (void)__atomic_add_fetch(&errors, wrong, __ATOMIC_SEQ_CST);
    (void)__atomic_add_fetch(&reads, i, __ATOMIC_SEQ_CST);
    (void)__atomic_sub_fetch(&readers, 1u, __ATOMIC_SEQ_CST);
    (void)kw_sem_give(&done);
}

static void nothing(void *arg) { (void)arg; }

static void writer(void *arg)
{
    static kw_timer_t t;

    (void)arg;
    kw_timer_init(&t, nothing, NULL);
    while (__atomic_load_n(&readers, __ATOMIC_SEQ_CST) != 0u) {
        kw_sim_time_advance(1000);
        (void)kw_timer_start(&t, 1, 0);         /* the earliest deadline: a new alarm
                                                 * 가장 이른 기한이므로 새 알람을 설정한다. */
        (void)__atomic_add_fetch(&epochs, 1u, __ATOMIC_SEQ_CST);
        if (NCORES < 4)
            kw_thread_yield();
    }
    (void)kw_timer_stop(&t);
    (void)kw_sem_give(&done);
}

static void test_readers(void)
{
    uint32_t i;

    readers = 3;
    spawn("writer", writer, NULL, 12, KW_CORE(0));
    for (i = 1; i < 4u; i++)
        spawn("reader", reader, NULL, 12, KW_CORE(i % NCORES));
    wait_done(4);
    printf("%u reads, %u epochs  ", reads, epochs);
    CHECK(errors == 0u && reads >= 1000000u && epochs >= 1000u && kw_sim_violations == 0u);
}

/* Each kernel timer looks how late it is; the virtual time stands while the host does something else.
 * 각 커널 타이머가 얼마나 늦었는지 확인한다. 호스트가 다른 일을 하는 동안 가상 시간은 멈춘다. */
static struct probe {
    kw_timer_t t;
    kw_tick_t due;
} probes[16];

static void expired(void *arg)
{
    struct probe *p = arg;

    late += kw_tick_get() > p->due + 1u;
    errors += kw_tick_get() < p->due;
    if (++fired < 3000u) {
        uint32_t d = 1u + fired * 7u % 13u;

        p->due = kw_tick_get() + d;
        (void)kw_timer_start(&p->t, d, 0);
    } else if (fired < 3000u + 16u) {
        (void)kw_sem_give(&done);
    }
}

static void test_alarms(void)
{
    uint32_t i;

    errors = 0;
    for (i = 0; i < 16u; i++) {
        kw_timer_init(&probes[i].t, expired, &probes[i]);
        probes[i].due = kw_tick_get() + 5u + i;
        CHECK(kw_timer_start(&probes[i].t, 5u + i, 0) == KW_OK);
    }
    wait_done(16);
    printf("%u fired, %u late  ", fired, late);
    CHECK(errors == 0u && fired >= 3000u && late == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_start)
    KW_TEST(test_readers)
    KW_TEST(test_alarms)
KW_TESTS_END
