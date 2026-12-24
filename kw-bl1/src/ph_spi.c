/* kw-bl1: PLACEHOLDER SPI controller: the real IP is unknown, the registers are invented: control at 0 (bit 0 on,
 * bit 1 chip select active), data at 4, status at 8 (bit 0 = byte exchanged). Mode 0, one byte at a time. A chip with
 * a real controller names another driver (KW_SPI in its chip.cmake), which defines the same three functions. */
#include "bl1.h"
#define S(off)     rd32(KW_CHIP_SPI_BASE + (off))
#define SW(off, v) wr32(KW_CHIP_SPI_BASE + (off), (v))

void spi_init(void)
{
    SW(0, 1);
}

void spi_cs(uint32_t on)
{
    SW(0, on ? 3u : 1u);
}

uint32_t spi_xfer(uint32_t tx)          /* after the bound it returns what the data register holds; the CRCs find it */
{
    uint32_t n = TMO(10);

    SW(4, tx & 0xFFu);
    while (!(S(8) & 1u) && --n)
        chip_wdt_kick();                /* a controller that never finishes costs seconds for one block */
    return S(4) & 0xFFu;
}
