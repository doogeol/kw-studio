/* The smallest firmware with a thread: what the kernel costs before the application does anything.
 * 스레드가 있는 최소 펌웨어다. 앱이 어떤 작업도 하기 전에 드는 커널 비용을 측정한다. */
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
    kw_kernel_init();                       /* first of all kernel calls / 모든 커널 호출 중 가장 먼저 한다. */
    (void)kw_thread_create(&blink, "blink", blink_main, NULL, blink_stack, sizeof blink_stack, 1, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();      /* the other cores; one that does not answer is left out
                                             * 다른 코어들 중 응답하지 않는 코어는 제외한다. */
    kw_kernel_start();                      /* never returns: from here on threads run
                                             * 반환하지 않는다. 여기부터 스레드가 실행된다. */
    return 0;
}
/* doc:end main */
