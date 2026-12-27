#include <kw/class.h>
#include <kw/device.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include "../../../../kw-rtos/tests/target/test_host.h"
#include <kw/drivers/clock.h>

static void run(void *arg)
{
    (void)arg;
    if (kw_dev_init(1) != 0)
        test_exit(2);
    const struct kw_device *clk = kw_dev_find_class("auxclk", KW_CLASS_CLOCK);
    if (!clk || kw_dev_get(clk) != KW_OK)
        test_exit(3);

    uint32_t hz = kw_clkdev_get_rate(clk, 0);
    int on = kw_clkdev_enable(clk, 0);
    int off = kw_clkdev_disable(clk, 0);
    int extra = kw_clkdev_disable(clk, 0);
    kw_dev_put(clk);

    (void)kw_printf("auxclk[0] = %lu Hz\n", (unsigned long)hz);
    (void)kw_printf("켜기=%d 끄기=%d 한 번 더 끄기=%d\n", on, off, extra);
    test_exit(hz == 0 || on != KW_OK || off != KW_OK || extra != KW_EINVAL);
}

static kw_thread_t worker;
static uint32_t stack[512];

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0 ||
        kw_thread_create(&worker, "worker", run, NULL, stack, sizeof stack, 2, KW_AFFINITY_ANY) != KW_OK)
        test_exit(1);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
