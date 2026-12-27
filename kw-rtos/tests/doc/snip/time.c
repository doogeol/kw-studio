/* doc/kernel/time.md: a period without drift, a one-shot timer, a time-out.
 * doc/kernel/time.md의 예제다. 오차가 누적되지 않는 주기, 일회성 타이머, 시간 초과를 다룬다. */
#include "doc_snip.h"

/* doc:begin period */
static void sample_every_20_ms(void)
{
    kw_tick_t start = kw_tick_get(), next = start;

    for (int i = 0; i < 3; i++) {
        next += KW_MS(20);                          /* from the last deadline, not from now: no drift
                                                     * 직전 마감 시각을 기준으로 잡아 오차가 누적되지 않는다. */
        (void)kw_thread_sleep_until(next);
        doc_print("sample %d, deadline +%u ms\n", i, (uint32_t)(next - start) * 1000u / KW_CFG_TICK_HZ);
    }
}
/* doc:end period */

/* doc:begin timer */
static kw_timer_t watchdog;
static uint32_t alarms;

static void too_late(void *arg)                     /* runs in the tick interrupt: short, never waits
                                                     * 틱 인터럽트에서 실행한다. 짧게 끝내고 절대 기다리지 않는다. */
{
    (*(uint32_t *)arg)++;
}

static void supervise(void)
{
    kw_timer_init(&watchdog, too_late, &alarms);
    (void)kw_timer_start(&watchdog, KW_MS(50), 0);  /* once, in 50 ms / 50 ms 후 한 번만 실행한다. */
    (void)kw_timer_stop(&watchdog);                 /* the work was done in time / 작업이 제시간에 끝났다. */
    doc_print("alarms after the stop: %u\n", alarms);

    (void)kw_timer_start(&watchdog, KW_MS(10), 0);
    doc_print("expired %u time\n", kw_timer_status_sync(&watchdog));    /* sleeps until it has expired / 만료될 때까지 잠든다. */
}
/* doc:end timer */

void doc_main(void)
{
    sample_every_20_ms();
    supervise();
}
