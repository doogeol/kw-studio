/* The smallest firmware with devices and a thread: it counts seconds.
 * 장치와 스레드가 있는 최소 펌웨어로 초를 센다. */
#include <kw/kw.h>
#include <kw/device.h>
#include <kw/kw_arch.h>
#include <kw/kw_version.h>

static kw_thread_t thread;
static uint32_t stack[256];
uint32_t hello_seconds;                                     /* for a debugger / 디버거용 */
const char hello_text[] = "hello, kw-rtos " KW_VERSION_STRING;

static void run(void *arg)
{
    (void)arg;
    (void)kw_dev_init(1);                                   /* a device that fails says so itself: kw_dev_error()
                                                             * 장치가 실패하면 kw_dev_error()로 직접 알린다. */
    for (;;) {
        kw_thread_sleep(KW_MS(1000));
        hello_seconds++;
    }
}

int main(void);
int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);
    if (kw_thread_create(&thread, hello_text, run, 0, stack, sizeof(stack), KW_PRIO_LOWEST - 1, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &thread);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
