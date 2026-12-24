/* kw-rom: SPI NOR, read only: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read with 3 address bytes. A controller that
 * does not finish a byte counts as "no chip" at once: with 10 ms for every byte of a block the other media and the
 * recovery stream would have to wait for most of a minute in every round. */
#include "rom.h"

static void op(uint32_t code)
{
    spi_cs(1);
    spi_xfer(code);
    spi_cs(0);
}

int nor_init(void)
{
    uint32_t n, st;

    spi_init();
    op(0xAB);                                           /* out of deep power-down, should a firmware have left it there */
    rom_delay_ms(1);
    op(0x66);
    op(0x99);
    for (n = 500; n; n--) {                             /* an erase cut by the reset may still run */
        rom_delay_ms(1);
        spi_cs(1);
        spi_xfer(0x05);
        st = spi_xfer(0xFF);
        spi_cs(0);
        if (st == SPI_TIMEOUT)
            break;
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no controller, no chip (0xFF) or busy for ever */
}

int nor_read(uint32_t off, uint8_t *dst, uint32_t len)
{
    uint32_t c;

    spi_cs(1);
    spi_xfer(0x03);
    spi_xfer(off >> 16);
    spi_xfer(off >> 8);
    spi_xfer(off);
    for (; len; len--) {
        c = spi_xfer(0xFF);
        if (c == SPI_TIMEOUT)
            break;
        *dst++ = (uint8_t)c;
    }
    spi_cs(0);
    return len ? -1 : 0;
}
