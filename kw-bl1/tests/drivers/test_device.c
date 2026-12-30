/* T18: check the registered device before its API, including on the write path.
 * T18: 쓰기 경로를 포함해 함수 표에 접근하기 전에 등록 장치와 종류를 확인한다. */
#include "host.h"
#include <kw/typed.h>

_Static_assert(sizeof(struct kw_device) == 2 * sizeof(void *), "two immutable pointers");
_Static_assert(sizeof(kw_flash_t) == 1 && sizeof(kw_mmc_t) == 1 && sizeof(kw_spi_t) == 1 &&
               sizeof(kw_clock_t) == 1 && sizeof(kw_serial_t) == 1 && sizeof(kw_watchdog_t) == 1, "one byte");

static uint32_t words[128], evaluated;

static const struct kw_device *once(const struct kw_device *candidate)
{
    ++evaluated;
    return candidate;
}

static void reject(const struct kw_device *d)
{
    uint8_t *p = (uint8_t *)words;
    uint32_t at = device_accesses(), feeds = kicks_seen;

    evaluated = 0;
    CHECK(kw_flash_init(once(d)) == -1 && evaluated == 1, "unregistered flash");
    CHECK(kw_flash_read(d, 256, 0, p) == -1, "flash read");
    CHECK(kw_flash_program(d, 0x20220, p, 4) == -1, "flash program");
    CHECK(kw_mmc_host_init(d) == -1 && kw_mmc_host_clock(d, 1) == -1, "MMC setup");
    CHECK(kw_mmc_host_cmd(d, KW_MMC_CMD0, 0, 0) == -1 && kw_mmc_host_read512(d, p) == -1 &&
          kw_mmc_host_write512(d, p) == -1, "MMC access");
#if defined(KW_DT_HAS_DW_MSHC) || defined(KW_DT_HAS_DWCMSHC)
    CHECK(kw_mmc_init(d) == -1 && kw_mmc_read(d, 1, 128, 0, p) == -1 &&
          kw_mmc_write(d, 1, 129, p, 32) == -1, "eMMC access");
    kw_mmc_done(d);
#endif
    kw_spi_init(d);
    kw_spi_cs(d, 1);
    CHECK(kw_spi_xfer(d, 3) == KW_SPI_TIMEOUT, "SPI access");
    kw_uart_init(d);
    kw_uart_putc(d, 'K');
    CHECK(kw_uart_getc(d, 1) == -1, "UART access");
    kw_uart_flush(d);
    CHECK(device_accesses() == at && kicks_seen == feeds, "bus or watchdog");
}

static void identities(void)
{
    kw_flash_t flash = KW_HANDLE(BOOT_FLASH);
    kw_mmc_t mmc = KW_HANDLE(BOOT_MMC);
    kw_serial_t serial = KW_HANDLE(RECOVERY_UART);
    const struct kw_device *f = kw_flash_unwrap(flash), *m = kw_mmc_unwrap(mmc);
    const struct kw_device *known = f ? f : m;
    struct kw_device copy = *known;
    uint8_t *p = (uint8_t *)words;
    uint32_t i, at = device_accesses(), feeds = kicks_seen;

    t_case("address before dereference");
    for (i = 0; i < 128; i++)
        words[i] = 0xC03A124Bu + i;
    reject(0);
    reject(&copy);
    reject((const struct kw_device *)(uintptr_t)1);
    CHECK(!kw_flash_bind(flash, &copy).slot && !kw_mmc_bind(mmc, &copy).slot, "unregistered copy");
    CHECK(!kw_flash_bind(flash, m).slot && !kw_mmc_bind(mmc, f).slot && !kw_serial_bind(serial, known).slot, "role");
    CHECK(kw_mmc_host_init(f) == -1 && kw_mmc_host_cmd(m, KW_MMC_NCMD, 0, 0) == -1 &&
          kw_mmc_host_cmd(m, UINT32_MAX, 0, 0) == -1, "MMC command table");
    CHECK(kw_mmc_host_write512(f, p) == -1 && kw_flash_program(m, 0x20220, p, 4) == -1, "wrong writer");
    CHECK(kw_flash_read(m, 256, 0, p) == -1 && kw_uart_getc(known, 1) == -1 &&
          kw_spi_xfer(known, 3) == KW_SPI_TIMEOUT, "wrong reader");
    CHECK(kw_mmc_bind(mmc, m).slot == mmc.slot && kw_flash_bind(flash, f).slot == flash.slot, "registered role");
    CHECK(kw_serial_bind(serial, kw_serial_unwrap(serial)).slot == serial.slot, "UART role");
    CHECK(kw_clock_unwrap(KW_HANDLE(CLOCK)) == (KW_DT_HAS_CLOCK ? KW_DEV_CLOCK : 0), "clock role");
    CHECK(kw_watchdog_unwrap(KW_HANDLE(WATCHDOG)) == (KW_DT_HAS_WATCHDOG ? KW_DEV_WATCHDOG : 0), "watchdog role");

    for (i = 0; i <= UINT8_MAX; ++i) {
        t_case("typed slot %u", i);
        CHECK(!kw_dev_resolve_slot((uint8_t)i, KW_CLASS_NONE) && !kw_dev_is(known, KW_CLASS_NONE), "unknown class");
#define CHECK_SLOT(name, id)                                                                                      \
        do {                                                                                                      \
            kw_##name##_t h = { (uint8_t)i };                                                                     \
            const struct kw_device *d = kw_##name##_unwrap(h);                                                    \
            CHECK(!d || (i && kw_dev_is(d, KW_CLASS_##id) && kw_##name##_bind(h, d).slot == i), #name " slot");   \
        } while (0);
        KW_DT_CLASSES(CHECK_SLOT)
#undef CHECK_SLOT
        if (!i || i != flash.slot)
            CHECK(kw_flash_read(((kw_flash_t){ (uint8_t)i }), 256, 0, p) == -1, "wrong flash slot");
        if (!i || i != mmc.slot)
            CHECK(kw_mmc_host_init(((kw_mmc_t){ (uint8_t)i })) == -1, "wrong MMC slot");
    }
    CHECK(at == device_accesses() && feeds == kicks_seen, "rejected call made an access");
    for (i = 0; i < 128; ++i)
        CHECK(words[i] == 0xC03A124Bu + i, "changed block at word %u", i);
}

void t18_devices(void)
{
    run_part(identities);
}
