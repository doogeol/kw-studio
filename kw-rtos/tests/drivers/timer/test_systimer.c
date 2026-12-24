/* Host test of the time base of the kernel on a timer device (drivers/timer/timer_sys.c), on the stand-in of the kernel: one
 * host thread and the virtual time of the bus. The test is the kernel: it counts what kw_alarm_isr() and kw_tick_isr() are
 * called for. The file is built for several devicetrees; RATE_BAD and PLAIN name those that cannot keep time. */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "timer/xtimer.h"
#include "xtimer_model.h"
#include <kw/kw.h>
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xtimer.h>
#include <kw/systimer.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct xtimer_model hw;
static uint32_t alarms, ticks, wrong_place;
#if !KW_CFG_TICK_FROM_SYSTIMER
static uint64_t alarm_tick;
#endif
static jmp_buf stopped;
static int fatal_code;

void kw_fatal_hook(int code, kw_thread_t *thread)
{
    fatal_code = thread == NULL ? code : -1;
    longjmp(stopped, 1);
}

void kw_alarm_isr(void)
{
    alarms++;
    wrong_place += !kw_is_in_isr();
#if !KW_CFG_TICK_FROM_SYSTIMER
    alarm_tick = kw_systimer_ticks();
#endif
}

void kw_tick_isr(void)
{
    ticks++;
    wrong_place += !kw_is_in_isr();
}

/* The chip after power-on with this value in the counter. probe: the early devices are probed, as main() has to do. */
static void world(uint32_t start, int probe)
{
    static const struct kw_sim_region r = { KW_DT_ST0_REG_BASE, KW_DT_ST0_REG_SIZE, &xtimer_model_ops, &hw, "st0" };
    const struct xtimer_cfg *cfg = kw_dev_st0.cfg;
    struct kw_sim_model_cfg wires = { .irq = { KW_DT_ST0_IRQ }, .param = { start, cfg->res.clk.id } };
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    xtimer_model_init(&hw, &kw_sim_host_env, &wires);
    CHECK(kw_sim_bus_map(&r) == KW_OK);
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(kw_dev_st0.data, 0, sizeof(struct xtimer_data));
    alarms = ticks = 0;
    if (probe)
        CHECK(kw_dev_init(0) == 0);
}

/* The code of the fatal error in which kw_systimer_start() ends, 0: none. */
static int start(void)
{
    fatal_code = 0;
    if (setjmp(stopped) == 0) {
        kw_systimer_start();
        kw_stub_start();
    }
    return fatal_code;
}

#if defined(RATE_BAD) || defined(PLAIN)
static void test_cannot_keep_time(void)
{
    world(0, 1);
    CHECK(kw_dev_is_ready(KW_DT_SYSTEM_TIMER) && start() == 5);
}
#define TESTS T(test_cannot_keep_time)

#elif KW_CFG_TICK_FROM_SYSTIMER
static void test_tick(void)
{
    uint32_t key;

    world(0xFFFFFF00u, 1);
    CHECK(start() == 0 && ticks == 0u);
    kw_sim_time_advance(999);
    CHECK(ticks == 0u);
    kw_sim_time_advance(1);
    CHECK(ticks == 1u);
    kw_sim_time_advance(999000);
    CHECK(ticks == 1000u && wrong_place == 0u && alarms == 0u);
    key = kw_irq_lock();
    kw_sim_time_advance(3500);
    CHECK(ticks == 1000u);
    kw_irq_unlock(key);
    CHECK(ticks == 1003u);                      /* late, but none is lost */
    kw_sim_time_advance(500);
    CHECK(ticks == 1004u);
}

static void test_not_ready(void)
{
    world(0, 0);
    CHECK(start() == 5);
}
#define TESTS T(test_not_ready), T(test_tick)

#else
#define NEVER UINT64_MAX

static uint64_t now_ms(void) { return kw_sim_time_us() / 1000u; }

/* First of all: the state is that of a program that has just begun. */
static void test_before_start(void)
{
    world(12345, 0);
    CHECK(start() == 5 && kw_systimer_ticks() == 0u);           /* main() has forgotten kw_dev_init(0) */
    world(12345, 1);
    kw_sim_time_advance(777000);
    CHECK(kw_systimer_ticks() == 0u);
    kw_systimer_alarm_set(7);                                   /* kept; the device is not touched */
    CHECK(kw_regfile_get(&hw.f, XTIMER_CTRL) == XTIMER_CTRL_EN);
    CHECK(start() == 0 && kw_systimer_ticks() == 0u && alarms == 0u);
    kw_sim_time_advance(6999);
    CHECK(kw_systimer_ticks() == 6u && alarms == 0u);
    kw_sim_time_advance(1);
    CHECK(kw_systimer_ticks() == 7u && alarms == 1u && alarm_tick == 7u && wrong_place == 0u);
}

static void test_ticks(void)
{
    uint32_t i, wrong = 0;

    world(0xFFFFF000u, 1);
    CHECK(start() == 0);
    for (i = 0; i < 100000u; i++) {
        kw_sim_time_advance(1u + i % 997u);
        wrong += kw_systimer_ticks() != now_ms();
    }
    CHECK(wrong == 0u && alarms == 0u);
}

/* Nobody sets an alarm for 3 x 2^32 counts: the driver looks at the counter by itself, once in 2^31 counts. */
static void test_wraps(void)
{
    uint64_t end = 3ull << 32;
    uint32_t wrong = 0, before;

    world(0xFFFFF000u, 1);
    CHECK(start() == 0);
    before = kw_stub_isr_count();
    while (kw_sim_time_us() < end) {
        kw_sim_time_advance(1u << 24);
        wrong += kw_systimer_ticks() != now_ms();
    }
    CHECK(wrong == 0u && alarms == 0u);
    CHECK(kw_stub_isr_count() - before >= 6u && kw_stub_isr_count() - before <= 7u);
    /* The same when nobody looks for a long while. The handler may be 2^31 counts late, not more. */
    kw_sim_time_advance(0x7C000000u);
    CHECK(kw_systimer_ticks() == now_ms());
}

static void test_alarm(void)
{
    uint64_t t;

    world(0xFFFFF000u, 1);
    CHECK(start() == 0);
    kw_sim_time_advance(10300);
    t = kw_systimer_ticks();
    CHECK(t == 10u);
    kw_systimer_alarm_set(t + 5u);
    kw_sim_time_advance(4699);
    CHECK(alarms == 0u);
    kw_sim_time_advance(1);
    CHECK(alarms == 1u && alarm_tick == t + 5u);
    kw_sim_time_advance(100000);
    CHECK(alarms == 1u);
    kw_systimer_alarm_set(kw_systimer_ticks());
    CHECK(alarms == 2u);
    kw_systimer_alarm_set(kw_systimer_ticks() - 3u);
    CHECK(alarms == 3u);
    kw_systimer_alarm_set(NEVER);
    kw_sim_time_advance(0x7FFFFFFFu);
    kw_sim_time_advance(0x7FFFFFFFu);
    CHECK(alarms == 3u && wrong_place == 0u);
    kw_systimer_alarm_set(kw_systimer_ticks() + 5000000u);      /* farther than one alarm of the device: 2^31 counts */
    kw_sim_time_advance(2147483000u);
    kw_sim_time_advance(2147483000u);
    CHECK(alarms == 3u);
    kw_sim_time_advance(705034000u);
    CHECK(alarms == 4u && kw_sim_violations == 0u);
}

/* Deadlines that move forward and back, at random: each one that stays is met in its tick. */
static void test_random_alarms(void)
{
    uint32_t i, seed = 1, wrong = 0;

    world(0x80000000u, 1);
    CHECK(start() == 0);
    for (i = 0; i < 50000u; i++) {
        uint32_t d, step;
        uint64_t t = kw_systimer_ticks();

        seed = seed * 1103515245u + 12345u;
        d = (seed >> 16) % 20u;
        step = (seed >> 8) % 3000u;
        alarms = 0;
        kw_systimer_alarm_set(t + d);
        kw_sim_time_advance(step);
        wrong += alarms != (now_ms() >= t + d);
        wrong += kw_systimer_ticks() != now_ms();
    }
    CHECK(wrong == 0u);
}
#define TESTS T(test_before_start), T(test_ticks), T(test_wraps), T(test_alarm), T(test_random_alarms)
#endif

int main(void)
{
#define T(fn) { #fn, fn }
    static const struct { const char *name; void (*fn)(void); } tests[] = { TESTS };
    uint32_t i;

    for (i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        tests[i].fn();
        if (kw_sim_violations != 0u)
            printf("%s: %s\n", tests[i].name, kw_sim_last_violation());
        CHECK(kw_sim_violations == 0u);
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
