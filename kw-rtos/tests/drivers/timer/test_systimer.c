/* Host test of the time base of the kernel on a timer device (drivers/timer/timer_sys.c), on the stand-in of the kernel: one
 * host thread and the virtual time of the bus. The test is the kernel: it counts what kw_alarm_isr() and kw_tick_isr() are
 * called for. The file is built for several devicetrees; RATE_BAD and PLAIN name those that cannot keep time.
 * 타이머 장치를 사용하는 커널 시간 기준(drivers/timer/timer_sys.c)을 커널 대역에서 호스트 스레드 하나와 버스 가상 시간으로
 * 테스트한다. 테스트가 커널 역할을 하며 kw_alarm_isr()과 kw_tick_isr() 호출로 처리하는 양을 센다. 여러 devicetree로 이 파일을
 * 빌드하며 RATE_BAD와 PLAIN은 시간을 유지할 수 없는 구성이다. */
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

/* The chip after power-on with this value in the counter. probe: the early devices are probed, as main() has to do.
 * 칩에 전원을 켠 직후 카운터에 이 값이 들어 있다. probe가 지정되면 main()에서 해야 하듯 초기 장치를 probe한다. */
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

/* The code of the fatal error in which kw_systimer_start() ends, 0: none.
 * kw_systimer_start()가 치명적 오류로 끝났을 때의 오류 코드다. 0이면 오류가 없다. */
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
    CHECK(ticks == 1003u);                      /* late, but none is lost / 늦었지만 손실은 없다. */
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

/* First of all: the state is that of a program that has just begun.
 * 가장 먼저 프로그램이 막 시작된 상태인지 확인한다. */
static void test_before_start(void)
{
    world(12345, 0);
    CHECK(start() == 5 && kw_systimer_ticks() == 0u);           /* main() has forgotten kw_dev_init(0)
                                                                 * main()에서 kw_dev_init(0)을 빠뜨렸다. */
    world(12345, 1);
    kw_sim_time_advance(777000);
    CHECK(kw_systimer_ticks() == 0u);
    kw_systimer_alarm_set(7);                                   /* kept; the device is not touched
                                                                 * 유지한다. 장치에 접근하지 않는다. */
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

/* Nobody sets an alarm for 3 x 2^32 counts: the driver looks at the counter by itself, once in 2^31 counts.
 * 3 × 2^32카운트 동안 아무도 알람을 설정하지 않는다. 드라이버는 2^31카운트마다 한 번씩 직접 카운터를 확인한다. */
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
    /* The same when nobody looks for a long while. The handler may be 2^31 counts late, not more.
     * 오랫동안 아무도 확인하지 않을 때도 같다. 핸들러는 최대 2^31카운트까지 늦어질 수 있다. */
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
    kw_systimer_alarm_set(kw_systimer_ticks() + 5000000u);      /* farther than one alarm of the device: 2^31 counts
                                                                 * 장치의 알람 한 번으로 처리할 수 있는 2^31카운트보다 멀다. */
    kw_sim_time_advance(2147483000u);
    kw_sim_time_advance(2147483000u);
    CHECK(alarms == 3u);
    kw_sim_time_advance(705034000u);
    CHECK(alarms == 4u && kw_sim_violations == 0u);
}

/* Deadlines that move forward and back, at random: each one that stays is met in its tick.
 * 기한을 무작위로 앞당기거나 늦춘다. 변경 없이 남은 기한은 각각 해당 틱에 맞춰 처리한다. */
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
