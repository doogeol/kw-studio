/* The boot sequence of every firmware: create the first thread, start the other cores, kw_kernel_start(). The first
 * thread enables an interrupt line at once, as the driver core does behind each probe. No core schedules before the boot
 * core is online, so the call succeeds whichever core runs the thread: r_first == 0, r_later == 0. */
#include "test_image.h"

KW_USED volatile int r_first = -99, r_later = -99;

static kw_thread_t t;
static uint32_t s[192];

FATAL_ENDS_THE_RUN

static void first_thread(void *arg)
{
    (void)arg;
    r_first = kw_arch_irq_enable(TEST_LINE, 1);
    while (!(kw_cores_online() & 1u)) { }
    r_later = kw_arch_irq_enable(TEST_LINE, 1);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&t, "first", first_thread, NULL, s, sizeof(s), 1, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
