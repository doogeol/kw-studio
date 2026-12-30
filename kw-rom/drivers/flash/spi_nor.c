/* kw-rom: SPI NOR on a controller of class "spi", read only: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read with 3 address
 * bytes. A controller that does not finish a byte counts as "no chip" at once: with 10 ms for every byte of a block the other
 * media and the recovery stream would have to wait for most of a minute in every round. And the chip lacks a byte that was not
 * finished: it would take the next one, an address, for a command. */
#include <kw/driver.h>
#include <kw/boot_share.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>

static uint32_t op(const struct kw_device *bus, uint32_t code)
{
    uint32_t result;

    kw_spi_cs(bus, 1);
    result = kw_spi_xfer(bus, code);
    if (code == 0x05 && result != KW_SPI_TIMEOUT)
        result = kw_spi_xfer(bus, 0xFF);
    kw_spi_cs(bus, 0);
    return result;
}

static int spi_nor_init(const struct kw_device *dev)
{
    const struct spi_nor_cfg *c = dev->cfg;
    const struct kw_device *bus = c->bus;
    uint32_t n, st;

    if (!kw_dev_is(bus, KW_CLASS_SPI))
        return -1;
    kw_spi_init(bus);
    op(bus, 0xAB);                                   /* out of deep power-down, should a firmware have left it there
                                                         * 펌웨어가 깊은 절전 상태로 두었을 수 있어 해당 상태에서 깨운다 */
    kw_delay_ms(1);
    op(bus, 0x66);
    op(bus, 0x99);
    for (n = 500; n; n--) {                             /* an erase cut by the reset may still run
                                                         * 리셋으로 중단된 지우기가 아직 진행 중일 수 있다 */
        kw_delay_ms(1);
        st = op(bus, 0x05);
        if (st == KW_SPI_TIMEOUT)
            break;
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no controller, no chip (0xFF) or busy for ever
                                                         * 컨트롤러가 없거나 칩이 없거나(0xFF) 계속 busy 상태다 */
}

static int spi_nor_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    const struct spi_nor_cfg *c = dev->cfg;
    const struct kw_device *bus = c->bus;
    int result = -1;
    uint32_t n, off;

    if (!kw_dev_is(bus, KW_CLASS_SPI))
        return -1;
    if (first > KW_ROM_NOR_CEIL >> 9 || blk >= (KW_ROM_NOR_CEIL >> 9) - first)
        return -1;
    off = (first + blk) << 9;
    kw_spi_cs(bus, 1);
    if (kw_spi_xfer(bus, 0x03) == KW_SPI_TIMEOUT)
        goto out;
    for (n = 24; n; n -= 8)             /* 24-bit address, high byte first / 상위 바이트부터 보낸다 */
        if (kw_spi_xfer(bus, off >> (n - 8)) == KW_SPI_TIMEOUT)
            goto out;
    for (n = 512; n; n--) {
        uint32_t byte = kw_spi_xfer(bus, 0xFF);
        if (byte == KW_SPI_TIMEOUT)
            goto out;
        *dst++ = (uint8_t)byte;
    }
    result = 0;
out:
    kw_spi_cs(bus, 0);
    return result;
}

const struct kw_flash_ops spi_nor_api = { .init = spi_nor_init, .read = spi_nor_read };
