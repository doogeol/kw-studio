/* A blocking call must not rely on the inter-processor interrupt of another core having arrived: thread `tg` (core 1)
 * gives two semaphores of core 0 in quick succession, so core 0 blocks again while a reschedule request for it is still
 * on its way. Run with a late interrupt (run_checks.py ... ipi=<steps>). Exit code: bit 0 a take returned without a
 * give, bit 1 a thread stayed blocked.
 * With a third core: it calls a function on core 0 all the time, so that its requests meet those of core 1 in every phase
 * of the handler there. Core 1 asks for nothing more until a call has come to its end: otherwise its next request would
 * hide that one has been lost. Bit 0: a call took too long, too. */
#include "test_image.h"

KW_USED volatile uint32_t rounds, woken;        /* both threads of core 0 have run */
#if KW_CFG_NUM_CORES > 2
KW_USED volatile uint32_t calls;                /* made and answered */
static volatile uint32_t called;
#define CALLS 6000u
static kw_thread_t tc;
static uint32_t stc[128];
#endif

static volatile uint32_t takes, gives, bad;
static kw_sem_t s, u;
static kw_thread_t t0, tu, tg;
static uint32_t st0[128], stu[128], stg[128];

FATAL_ENDS_THE_RUN

static void spin(uint32_t n)
{
    for (; n; n--)
        __asm volatile("nop");
}

static void f0(void *arg)
{
    (void)arg;
    for (;;) {
        if (kw_sem_take(&s, KW_FOREVER) != KW_OK || takes >= gives)
            bad++;
        else
            takes++;
    }
}

static void fu(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&u, KW_FOREVER);
        woken++;
    }
}

#if KW_CFG_NUM_CORES > 2
static void count(void *arg)
{
    (void)arg;
    called++;
}

static void fc(void *arg)
{
    (void)arg;
    while (calls < CALLS) {
        if (kw_smp_call(1u, count, NULL) != KW_OK || called != calls + 1u)
            bad++;
        calls++;
        spin(calls % 61u);
    }
    for (;;)
        (void)kw_thread_sleep(100);
}
#endif

static void fg(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 3000u; i++) {
        gives++;
        (void)kw_sem_give(&s);
        spin(i & 127u);
        (void)kw_sem_give(&u);                  /* wakes the more urgent thread of core 0 */
        spin(60u + (i & 31u));
#if KW_CFG_NUM_CORES > 2
        {
            uint32_t before = calls, n;

            for (n = 0; n < 20000u && calls == before && before < CALLS; n++) { }
            if (n == 20000u)
                finish(1);
        }
#endif
        rounds++;
    }
    for (i = 0; i < 400u && takes < gives && !bad; i++)
        (void)kw_thread_sleep(1);
#if KW_CFG_NUM_CORES > 2
    while (calls < CALLS)
        (void)kw_thread_sleep(1);
#endif
    finish((bad ? 1u : 0u) | (takes < gives ? 2u : 0u));
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&s, 0, 0);
    kw_sem_init(&u, 0, 0);
    (void)kw_thread_create(&t0, "t0", f0, NULL, st0, sizeof(st0), 8, 1u);
    (void)kw_thread_create(&tu, "tu", fu, NULL, stu, sizeof(stu), 6, 1u);
    (void)kw_thread_create(&tg, "tg", fg, NULL, stg, sizeof(stg), 5, 2u);
#if KW_CFG_NUM_CORES > 2
    (void)kw_thread_create(&tc, "call", fc, NULL, stc, sizeof(stc), 5, 4u);
#endif
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
