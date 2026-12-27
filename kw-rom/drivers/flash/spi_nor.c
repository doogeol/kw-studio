/* kw-rom: SPI NOR on a controller of class "spi", read only: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read with 3 address
 * bytes. A controller that does not finish a byte counts as "no chip" at once: with 10 ms for every byte of a block the other
 * media and the recovery stream would have to wait for most of a minute in every round. And the chip lacks a byte that was not
 * finished: it would take the next one, an address, for a command. */
#include <kw/rom.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>

static void op(const struct kw_device *bus, uint32_t code)
{
    kw_spi_cs(bus, 1);
    kw_spi_xfer(bus, code);
    kw_spi_cs(bus, 0);
}

static int spi_nor_init(const struct kw_device *dev)
{
    const struct spi_nor_cfg *c = dev->cfg;
    uint32_t n, st;

    kw_spi_init(c->bus);
    op(c->bus, 0xAB);                                   /* out of deep power-down, should a firmware have left it there
                                                         * 펌웨어가 깊은 절전 상태로 두었을 수 있어 해당 상태에서 깨운다 */
    kw_delay_ms(1);
    op(c->bus, 0x66);
    op(c->bus, 0x99);
    for (n = 500; n; n--) {                             /* an erase cut by the reset may still run
                                                         * 리셋으로 중단된 지우기가 아직 진행 중일 수 있다 */
        kw_delay_ms(1);
        kw_spi_cs(c->bus, 1);
        st = kw_spi_xfer(c->bus, 0x05);
        if (st != KW_SPI_TIMEOUT)
            st = kw_spi_xfer(c->bus, 0xFF);
        kw_spi_cs(c->bus, 0);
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
    uint32_t in, n, off, len = 512;

    if (first > KW_ROM_NOR_CEIL >> 9 || blk >= (KW_ROM_NOR_CEIL >> 9) - first)
        return -1;                                      /* behind the slots: nothing is sent
                                                         * slot 범위 뒤이므로 아무것도 보내지 않는다 */
    off = (first + blk) << 9;
    kw_spi_cs(c->bus, 1);
    in = kw_spi_xfer(c->bus, 0x03);                     /* three bytes of the address follow / 주소 3바이트가 뒤따른다 */
    for (n = 3; n && in != KW_SPI_TIMEOUT; n--, off <<= 8)
        in = kw_spi_xfer(c->bus, off >> 16);
    for (; len && in != KW_SPI_TIMEOUT; len--) {
        in = kw_spi_xfer(c->bus, 0xFF);
        *dst++ = (uint8_t)in;
    }
    kw_spi_cs(c->bus, 0);
    return in == KW_SPI_TIMEOUT ? -1 : 0;
}

const struct kw_flash_ops spi_nor_api = { .init = spi_nor_init, .read = spi_nor_read };
