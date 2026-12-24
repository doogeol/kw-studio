/* A blocking call must not rely on the inter-processor interrupt of another core having arrived: thread `tg` (core 1)
 * gives two semaphores of core 0 in quick succession, so core 0 blocks again while a reschedule request for it is still
 * on its way. Run with a late interrupt (run_checks.py ... ipi=<steps>). Exit code: bit 0 a take returned without a
 * give, bit 1 a thread stayed blocked. */
#include "test_image.h"

KW_USED volatile uint32_t rounds, woken;        /* both threads of core 0 have run */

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
        rounds++;
    }
    for (i = 0; i < 400u && takes < gives && !bad; i++)
        (void)kw_thread_sleep(1);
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
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
