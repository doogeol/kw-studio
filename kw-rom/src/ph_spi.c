/* kw-rom: SPI controller, PLACEHOLDER: the real IP is unknown. The three registers are invented: 0x00 control (bit 0
 * enable, bit 1 chip select), 0x04 data (a write starts one byte), 0x08 status (bit 0 byte finished). A driver for the
 * real controller replaces this file and keeps the three functions of rom.h with all they promise there. */
#include "rom.h"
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

uint32_t spi_xfer(uint32_t tx)
{
    uint32_t n = TMO(10);

    SW(4, tx & 0xFFu);
    while (!(S(8) & 1u)) {
        chip_wdt_kick();
        if (!--n)
            return SPI_TIMEOUT;
    }
    return S(4) & 0xFFu;
}
