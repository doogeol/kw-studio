/* Not for a program: the clocks belong to the drivers, because nobody takes back the enable of a program that is stopped.
 * 프로그램이 켠 클록을 프로그램 정지 시 되돌릴 주체가 없으므로 클록은 드라이버만 제어한다. */
#include <kw/app.h>
#include <kw/device.h>
#include <kw/drivers/clock.h>

static int gate(int argc, char **argv)
{
    const struct kw_device *dev = kw_dev_find(argv[0]);

    return dev == NULL ? KW_ENODEV : kw_clkdev_enable(dev, (uint32_t)argc);
}
KW_APP("gate", 1, gate, 512, KW_PRIO_LOWEST / 2);
