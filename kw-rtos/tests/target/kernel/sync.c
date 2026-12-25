/* After kw_arch_irq_disable() + kw_arch_irq_sync() from another core no handler of the line starts or still runs. Thread
 * `ta` (core 1) enables, disables and syncs the line again and again while the runner pends it all the time and ordinary
 * reschedule requests keep the IPI handler of core 0 busy (run_checks.py ... line=<gap>).
 *
 * v_late: a handler ran to its end after a sync. Without the driver core the handler is the one here and sees more:
 * v_start: it started, v_end: it still ran. v_alone: it ran long after a disable without a sync. All must stay 0.
 *
 * With MOVES the thread goes to the interrupt core between the disable and the sync, faster than its request, which the
 * runner holds back (ipi=<steps>): the sync then has to serve the request itself. */
#include "test_image.h"

#ifdef MOVES
#define ROUNDS 300u
#else
#define ROUNDS 3000u
#endif
#define HANDLER_TURNS 40u

KW_USED volatile uint32_t v_start, v_end, v_late, v_alone, rounds, served;

static volatile uint32_t gone, woken;
static kw_sem_t k;
static kw_thread_t ta, tk;
static uint32_t sa[160], sk[128];

FATAL_ENDS_THE_RUN

static void spin(uint32_t n)
{
    for (; n; n--)
        __asm volatile("nop");
}

#if KW_CFG_DRIVER_MODEL                 /* the driver core masks and counts a line that nobody serves */
#include <kw/device.h>
static uint32_t line_runs(void) { return *(volatile uint32_t *)&kw_irq_spurious; }
#else
static volatile uint32_t runs;
static uint32_t line_runs(void) { return runs; }
void kw_irq_dispatch(uint32_t line)
{
    if (line != TEST_LINE)
        finish(0xE002);
    if (gone)
        v_start++;
    spin(HANDLER_TURNS);
    if (gone)
        v_end++;
    runs++;
}
#endif

static void fk(void *arg)
{
    (void)arg;
    for (;;) {
#ifdef MOVES
        kw_thread_yield();                      /* core 0 looks for threads without being asked */
#else
        (void)kw_sem_take(&k, KW_FOREVER);
        woken++;
#endif
    }
}

static void fa(void *arg)
{
    uint32_t i, n;

    (void)arg;
    for (i = 0; i < ROUNDS; i++) {
        gone = 0;
        kw_arch_mb();
        if (kw_arch_irq_enable(TEST_LINE, 1) != KW_OK)
            finish(0xE001);
        spin(i % 97u);
        (void)kw_sem_give(&k);                  /* an ordinary reschedule request for core 0 */
        spin(i % 31u);
        kw_arch_irq_disable(TEST_LINE);         /* what the driver core does before remove() */
#ifdef MOVES
        (void)kw_thread_migrate(NULL, 0);
#endif
        kw_arch_irq_sync(TEST_LINE);
        gone = 1;                               /* remove(), then the memory of the driver goes */
        kw_arch_mb();
        n = line_runs();
        spin(300u);
        if (line_runs() != n)
            v_late++;
#ifdef MOVES
        (void)kw_thread_migrate(NULL, 1);
#endif
        rounds++;
    }
    served = line_runs();
    gone = 0;
    for (i = 0; i < 20u; i++) {
        (void)kw_arch_irq_enable(TEST_LINE, 1);
        spin(1000u);
        kw_arch_irq_disable(TEST_LINE);
        spin(5000u);                            /* The interrupt core has had time to serve the request. Not less: its handlers
                                                 * of the line take nearly all of its time and keep the request waiting. */
        n = line_runs();
        spin(1000u);
        if (line_runs() != n)
            v_alone++;
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&k, 0, 0);
    (void)kw_thread_create(&ta, "ta", fa, NULL, sa, sizeof(sa), 5, 2u);
    (void)kw_thread_create(&tk, "tk", fk, NULL, sk, sizeof(sk), 6, 1u);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
