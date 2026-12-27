/* An I2C target with four own addresses: the device with its alert address, the frames that control threads, and the meter of
 * examples.c on the controller i2c0 of the board.
 * 보드의 i2c0 컨트롤러에서 자체 주소 4개를 쓰는 I2C 타깃이다. examples.c의 장치와 경고 주소, 스레드를 제어하는 프레임,
 * 계량기를 사용한다. */
#include "examples.h"
#include "devicetree_generated.h"
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fw.h>

#define PRIO (KW_PRIO_LOWEST / 2)

static kw_thread_t starter;
static uint32_t starter_stack[192];

/* A thread, because devices are probed in one and a registration waits for the bus.
 * 장치 탐색을 스레드에서 하고 등록 시 버스를 기다리므로 스레드를 쓴다. */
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
    kw_kernel_start();                  /* never returns / 반환하지 않는다 */
    return 0;
}
