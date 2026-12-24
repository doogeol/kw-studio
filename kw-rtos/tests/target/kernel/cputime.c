/* The CPU time of threads, counted with the cycle counter of each core (DWT_CYCCNT): a thread that never waits gets the time
 * that nobody else takes, one that sleeps gets next to none, and a counter that starts again at 0 changes nothing. */
#include "test_image.h"

#define DEMCR  (*(volatile uint32_t *)0xE000EDFCu)
#define CYCCNT (*(volatile uint32_t *)0xE0001004u)
#define TICKS  60u
#define WHOLE  (TICKS * 1000000u / KW_CFG_TICK_HZ)      /* the measured time in microseconds */

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, busy_us, quiet_us, wrapped;

static kw_thread_t tmain, tbusy, tquiet;
static uint32_t smain[160], sbusy[96], squiet[128];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void busy(void *arg)
{
    (void)arg;
    for (;;)
        if (CYCCNT < 0x80000000u)
            wrapped = 1;
}

static void quiet(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_thread_sleep(10);
}

static uint32_t time_of(kw_thread_t *t)
{
    kw_thread_info_t info;

    MUST(kw_thread_get_info(t, &info) == KW_OK);
    return (uint32_t)info.run_us;
}

static void main_thread(void *arg)
{
    uint32_t a, b;

    (void)arg;
    (void)kw_thread_sleep(15);                  /* both have been switched out: their times are of now, or nearly */
    a = time_of(&tbusy);
    b = time_of(&tquiet);
    (void)kw_thread_sleep(TICKS);
    busy_us = time_of(&tbusy) - a;
    quiet_us = time_of(&tquiet) - b;
    MUST(wrapped == 1u);
    MUST(busy_us > WHOLE - WHOLE / 8u && busy_us <= WHOLE + WHOLE / 32u);
    MUST(quiet_us > 0u && quiet_us < WHOLE / 16u);
    finish(0);
}

int main(void)
{
    const uint32_t core = 1u << (KW_CFG_NUM_CORES - 1u);        /* the last one: not that of the ticks, if there are two */

    DEMCR |= 1u << 24;
    CYCCNT = 0u - 30u * (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ);       /* of core 0: wraps in the measured time */
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, 1u);
    (void)kw_thread_create(&tbusy, "busy", busy, NULL, sbusy, sizeof(sbusy), 8, core);
    (void)kw_thread_create(&tquiet, "quiet", quiet, NULL, squiet, sizeof(squiet), 6, core);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
