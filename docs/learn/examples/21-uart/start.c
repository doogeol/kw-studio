/* 21~24강 공통. qemu_m3에서 실행하고 테스트용 세미호스팅으로 끝낸다. */
#include <kw/diag.h>
#include <kw/drivers/serial.h>
#include "../../../../kw-rtos/tests/target/test_host.h"
#include "lesson.h"

static kw_thread_t worker;
static uint32_t stack[1024] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

static void run(void *arg)
{
    (void)arg;
    int r = kw_dev_init(1);
    if (r == 0)
        r = run_lesson();
    if (r != KW_OK)
        (void)kw_printf("실패 %d (%s)\n", r, kw_err_text(r));

    const struct kw_device *console = kw_console_dev();
    if (!console || kw_serial_flush(console, 100) != KW_OK)
        test_exit(3);
    test_exit(r == KW_OK ? 0 : 1);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_diag_init();
    if (kw_dev_init(0) != 0 ||
        kw_thread_create(&worker, "worker", run, NULL, stack, sizeof stack,
                         KW_PRIO_LOWEST / 2, KW_AFFINITY_ANY) != KW_OK)
        test_exit(2);
    kw_kernel_start();
    return 0;
}
