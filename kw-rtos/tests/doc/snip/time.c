/* doc/kernel/time.md: a period without drift, a one-shot timer, a time-out. */
#include "doc_snip.h"

/* doc:begin period */
static void sample_every_20_ms(void)
{
    kw_tick_t start = kw_tick_get(), next = start;

    for (int i = 0; i < 3; i++) {
        next += KW_MS(20);                          /* from the last deadline, not from now: no drift */
        (void)kw_thread_sleep_until(next);
        doc_print("sample %d, deadline +%u ms\n", i, (uint32_t)(next - start) * 1000u / KW_CFG_TICK_HZ);
    }
}
/* doc:end period */

/* doc:begin timer */
static kw_timer_t watchdog;
static uint32_t alarms;

static void too_late(void *arg)                     /* runs in the tick interrupt: short, never waits */
{
    (*(uint32_t *)arg)++;
}

static void supervise(void)
{
    kw_timer_init(&watchdog, too_late, &alarms);
    (void)kw_timer_start(&watchdog, KW_MS(50), 0);  /* once, in 50 ms */
    (void)kw_timer_stop(&watchdog);                 /* the work was done in time */
    doc_print("alarms after the stop: %u\n", alarms);

    (void)kw_timer_start(&watchdog, KW_MS(10), 0);
    doc_print("expired %u time\n", kw_timer_status_sync(&watchdog));    /* sleeps until it has expired */
}
/* doc:end timer */

void doc_main(void)
{
    sample_every_20_ms();
    supervise();
}
