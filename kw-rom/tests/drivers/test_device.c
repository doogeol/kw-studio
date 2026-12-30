/* A foreign device can even have a real API and configuration. No rejected
 * argument may reach the bus, the command table or the destination. */
#include "harness.h"
#include "tests.h"
#include <kw/typed.h>

_Static_assert(sizeof(struct kw_device) == 2 * sizeof(void *), "two ROM pointers");
_Static_assert(sizeof(kw_flash_t) == 1 && sizeof(kw_mmc_t) == 1 && sizeof(kw_spi_t) == 1 &&
               sizeof(kw_serial_t) == 1 && sizeof(kw_watchdog_t) == 1, "one byte per handle");

static uint32_t dst[128];
static unsigned calls;

static const struct kw_device *once(const struct kw_device *dev)
{
    calls++;
    return dev;
}

static void refused(const struct kw_device *dev)
{
    uint64_t before = now;
    uint8_t *buf = (uint8_t *)dst;
    calls = 0;
    CHECK(kw_flash_init(once(dev)) == -1 && calls == 1, "flash init or repeated argument");
    CHECK(kw_flash_read(dev, 0, 0, buf) == -1, "flash read");
    kw_spi_init(dev);
    kw_spi_cs(dev, 1);
    CHECK(kw_spi_xfer(dev, 0x05) == KW_SPI_TIMEOUT, "SPI");
    kw_uart_init(dev);
    kw_uart_putc(dev, 'X');
    CHECK(kw_uart_getc(dev, 1) == -1, "serial");
    kw_uart_flush(dev);
    CHECK(kw_mmc_host_init(dev) == -1 && kw_mmc_host_clock(dev, 1) == -1, "MMC init");
    CHECK(kw_mmc_host_read512(dev, buf) == -1 && kw_mmc_host_cmd(dev, KW_MMC_CMD0, 0, 0) == -1, "MMC I/O");
#if KW_DT_BOOT_EMMC
    CHECK(kw_mmc_init(dev) == -1 && kw_mmc_read(dev, 0, KW_ROM_LBA_FLOOR, 0, buf) == -1, "eMMC");
    kw_mmc_done(dev);
#endif
    CHECK(now == before, "device access");
}

void test_devices(void)
{
    uint64_t before;
    uint32_t accesses = device_accesses();
    unsigned i;
    const struct kw_device *known = KW_DT_BOOT_NOR ? KW_DEV_BOOT_FLASH : KW_DEV_BOOT_MMC;
    struct kw_device copy = *known;
    kw_flash_t flash = KW_HANDLE(BOOT_FLASH);
    kw_mmc_t mmc = KW_HANDLE(BOOT_MMC);
    kw_serial_t serial = KW_HANDLE(RECOVERY_UART);
    t_case("identity before dereference");
    before = now;
    for (i = 0; i < COUNT(dst); i++)
        dst[i] = i;
    refused(0);
    refused(&copy);
    refused((const struct kw_device *)(uintptr_t)1);
    CHECK(!kw_flash_bind(flash, &copy).slot && !kw_mmc_bind(mmc, &copy).slot, "unregistered copy");
    CHECK(!kw_flash_bind(flash, 0).slot && !kw_serial_bind(serial, known).slot, "wrong role");
    CHECK(kw_uart_getc(known, 1) == -1, "storage passed to UART");
    CHECK(kw_spi_xfer(known, 0x05) == KW_SPI_TIMEOUT, "storage passed to SPI");
    CHECK(kw_mmc_host_cmd(known, KW_MMC_NCMD, 0, 0) == -1, "command outside table");
#if KW_DT_BOOT_EMMC
    CHECK(kw_mmc_bind(mmc, KW_DEV_BOOT_MMC).slot == mmc.slot && mmc.slot, "eMMC role");
    CHECK(kw_mmc_host_cmd(mmc, UINT32_MAX, 0, 0) == -1, "command wrap");
    CHECK(kw_flash_init(KW_DEV_BOOT_MMC) == -1, "eMMC passed to flash");
#else
    CHECK(!mmc.slot, "unavailable eMMC");
#endif
#if KW_DT_BOOT_NOR
    CHECK(kw_flash_bind(flash, KW_DEV_BOOT_FLASH).slot == flash.slot && flash.slot, "flash role");
#if defined(KW_DT_HANDLE_NOR0) && defined(KW_DT_HANDLE_SPI0) && defined(KW_DT_HAS_SPI_NOR)
    CHECK(kw_flash_unwrap(KW_HANDLE(NOR0)) == KW_DEV_BOOT_FLASH, "flash label");
    CHECK(kw_spi_unwrap(KW_HANDLE(SPI0)) == ((const struct spi_nor_cfg *)KW_DEV_BOOT_FLASH->cfg)->bus, "parent");
#endif
    CHECK(kw_mmc_host_init(KW_DEV_BOOT_FLASH) == -1, "flash passed to MMC");
#else
    CHECK(!flash.slot, "unavailable flash");
#endif
#if KW_DT_BOOT_STREAM
    CHECK(kw_serial_bind(serial, KW_DEV_RECOVERY_UART).slot == serial.slot && serial.slot, "UART role");
    CHECK(kw_flash_read(KW_DEV_RECOVERY_UART, 0, 0, (uint8_t *)dst) == -1, "UART passed to flash");
#else
    CHECK(!serial.slot, "unavailable UART");
#endif
    for (i = 0; i <= UINT8_MAX; i++) {
        kw_flash_t f = { (uint8_t)i };
        kw_mmc_t m = { (uint8_t)i };
        kw_serial_t s = { (uint8_t)i };
        kw_spi_t b = { (uint8_t)i };
        kw_watchdog_t w = { (uint8_t)i };
        const struct kw_device *bus = kw_spi_unwrap(b);
        t_case("slot %u", i);
        CHECK(!kw_dev_resolve_slot((uint8_t)i, KW_CLASS_NONE) && !kw_dev_is(known, KW_CLASS_NONE), "no class");
        if (bus)
            CHECK(i && kw_dev_is(bus, KW_CLASS_SPI) && kw_spi_bind(b, bus).slot == i, "bus slot");
        else
            CHECK(kw_spi_xfer(b, 0x05) == KW_SPI_TIMEOUT, "bad bus slot");
        if (!i || i != KW_HANDLE(WATCHDOG).slot)
            CHECK(!kw_watchdog_unwrap(w), "bad watchdog slot");
        else
            CHECK(kw_watchdog_unwrap(w) == (KW_DT_HAS_WATCHDOG ? KW_DEV_WATCHDOG : 0), "watchdog role");
        if (!i || i != flash.slot)
            CHECK(!kw_flash_unwrap(f) && kw_flash_init(f) == -1, "bad flash slot");
        else
            CHECK(kw_flash_unwrap(f) == (KW_DT_BOOT_NOR ? KW_DEV_BOOT_FLASH : 0), "flash slot");
        if (!i || i != mmc.slot)
            CHECK(!kw_mmc_unwrap(m) && kw_mmc_host_init(m) == -1, "bad MMC slot");
        else
            CHECK(kw_mmc_unwrap(m) == (KW_DT_BOOT_EMMC ? KW_DEV_BOOT_MMC : 0), "MMC slot");
        if (!i || i != serial.slot)
            CHECK(!kw_serial_unwrap(s) && kw_uart_getc(s, 1) == -1, "bad UART slot");
        else
            CHECK(kw_serial_unwrap(s) == (KW_DT_BOOT_STREAM ? KW_DEV_RECOVERY_UART : 0), "UART slot");
    }
    CHECK(before == now && device_accesses() == accesses, "bus accessed by a rejected call");
    for (i = 0; i < COUNT(dst); i++)
        CHECK(dst[i] == i, "destination changed");
}
