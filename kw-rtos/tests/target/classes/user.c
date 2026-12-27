/* A program that calls one function or more of every class: what the firmware exports to programs.
 * 클래스마다 하나 이상의 함수를 호출해 펌웨어가 프로그램에 내보내는 기능을 확인한다. */
#include <kw/app.h>
#include <kw/device.h>
#include <kw/drivers/block.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/i2c.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/spmi.h>
#include <kw/drivers/timer.h>
#include <kw/drivers/watchdog.h>
#include <kw/emmc.h>
#include <kw/storage.h>

static uint8_t bytes[512];

static int user(int argc, char **argv)
{
    static const struct kw_spi_config cfg = { .hz = 1000000u, .bits = 8, .cs = 1 };
    const struct kw_spi_buf buf = { .rx = bytes, .len = 4 };
    const struct kw_device *dev = kw_dev_find(argv[0]);
    const struct kw_partition *part = kw_part_find(9);
    int r = 0;

    if (dev == NULL || part == NULL)
        return KW_ENODEV;
    switch (argc) {
    case 0: r = kw_clkdev_get_rate(dev, 0) != 0u; break;
    case 1: r = kw_serial_read(dev, bytes, 1, KW_NO_WAIT) + kw_serial_write(dev, bytes, 1); break;
    case 2: r = kw_i2c_read(dev, 0x2D, bytes, 1); break;
    case 3: r = kw_spi_transfer(dev, &cfg, &buf, 1); break;
    case 4: r = kw_flash_read(dev, 0, bytes, 16); break;
    case 5: r = kw_block_read(dev, 0, bytes, 1); break;
    case 6: r = kw_spmi_read(dev, 0, 0, bytes, 1); break;
    case 7: r = (int)kw_hwtimer_read(dev); break;
    case 8: r = kw_wdt_feed(dev); break;
    case 9: r = kw_dma_status(dev, 0, NULL); break;
    case 10: r = kw_emmc_read(dev, KW_EMMC_AREA_USER, 0, bytes, 1); break;
    default: r = kw_part_read(part, 0, bytes, 1); break;
    }
    return r;
}
KW_APP("user", 1, user, 512, KW_PRIO_LOWEST / 2);
