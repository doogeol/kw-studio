/* kw-bl1: SPI NOR: 0xAB wake, 0x66/0x99 reset, 0x05 status, 0x03 read, 0x06 + 0x02 program (state words only). */
#include "bl1.h"

static void op(uint32_t code)
{
    spi_cs(1);
    spi_xfer(code);
    spi_cs(0);
}

static int nor_wait(uint32_t ms)
{
    uint32_t st;

    for (; ms; ms--) {
        bl1_delay_ms(1);
        spi_cs(1);
        spi_xfer(0x05);
        st = spi_xfer(0xFF);
        spi_cs(0);
        if (!(st & 1u))
            return 0;
    }
    return -1;                                          /* no chip (0xFF) or busy for ever */
}

int nor_init(void)
{
    spi_init();
    op(0xAB);                                           /* out of deep power-down, should a firmware have left it there */
    bl1_delay_ms(1);
    op(0x66);
    op(0x99);
    return nor_wait(500);                               /* an erase cut by the reset may still run */
}

void nor_read(uint32_t off, uint8_t *dst, uint32_t len)
{
    spi_cs(1);
    spi_xfer(0x03);
    spi_xfer(off >> 16);
    spi_xfer(off >> 8);
    spi_xfer(off);
    while (len--)
        *dst++ = (uint8_t)spi_xfer(0xFF);
    spi_cs(0);
}

int nor_program(uint32_t off, const uint8_t *src, uint32_t len)     /* inside one 256-byte page */
{
    op(0x06);
    spi_cs(1);
    spi_xfer(0x02);
    spi_xfer(off >> 16);
    spi_xfer(off >> 8);
    spi_xfer(off);
    while (len--)
        spi_xfer(*src++);
    spi_cs(0);
    return nor_wait(20);
}
