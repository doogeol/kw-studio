/* The smallest firmware with a thread: what the kernel costs before the application does anything. */
#include <kw/kw.h>
#include <kw/kw_arch.h>

static kw_thread_t blink;
static uint32_t blink_stack[96] __attribute__((aligned(8)));
KW_USED volatile uint32_t level;

static void blink_main(void *arg)
{
    (void)arg;
    for (;;) {
        level ^= 1u;
        (void)kw_thread_sleep(KW_MS(500));
    }
}

/* doc:begin main */
int main(void)
{
    kw_kernel_init();                       /* first of all kernel calls */
    (void)kw_thread_create(&blink, "blink", blink_main, NULL, blink_stack, sizeof blink_stack, 1, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();      /* the other cores; one that does not answer is left out */
    kw_kernel_start();                      /* never returns: from here on threads run */
    return 0;
}
/* doc:end main */
