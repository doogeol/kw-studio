/* An I2C target with four own addresses: the device with its alert address, the frames that control threads, and the meter of
 * examples.c on the controller i2c0 of the board. */
#include "examples.h"
#include "devicetree_generated.h"
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fw.h>

#define PRIO (KW_PRIO_LOWEST / 2)

static kw_thread_t starter;
static uint32_t starter_stack[192];

/* A thread, because devices are probed in one and a registration waits for the bus. */
static void start(void *arg)
{
    const struct kw_device *bus = KW_DT_ALIAS_I2C0;
    int r;

    (void)arg;
    (void)kw_dev_init(1);
    r = device_start(bus);
    if (r == KW_OK)
        r = control_start(bus);
    if (r == KW_OK)
        r = meter_start(bus);
    if (r != KW_OK)
        kw_fatal_hook(2, (void *)(uintptr_t)bus);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);
    if (examples_init(PRIO) != KW_OK ||
        kw_thread_create(&starter, "starter", start, NULL, starter_stack, sizeof starter_stack, PRIO, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &starter);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();                  /* never returns */
    return 0;
}
