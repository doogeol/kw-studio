/* kw-bl1: driver "xspi", class spi, for a PLACEHOLDER SPI controller: the real IP is unknown, the registers are invented:
 * control at 0 (bit 0 on, bit 16 chip select active; mode 0, one data line and chip select 0 are zeros), clock divider at 4, data
 * at 8, status at 12 (bit 0 = busy, bit 1 = a byte came in). It has FIFOs and request lines for DMA; BL1 sends one byte at a time and
 * takes the byte that came in before the next. A real controller gets a driver of its own beside this one. */
#include <kw/bl1.h>
#include <kw/drivers/spi.h>

enum { CTRL = 0, CLKDIV = 4, DATA = 8, STATUS = 12 };
#define CTRL_EN    1u                   /* 0: the FIFOs are emptied, a byte on the wire stops, the chip select is released */
#define CTRL_CSON  0x10000u
#define ST_BUSY    1u
#define ST_RXVALID 2u

static void xspi_init(const struct kw_device *dev)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CTRL, 0);
    wr32(c->base + CLKDIV, c->div);
    wr32(c->base + CTRL, CTRL_EN);
}

static void xspi_cs(const struct kw_device *dev, uint32_t on)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CTRL, on ? CTRL_EN | CTRL_CSON : CTRL_EN);
}

static uint32_t xspi_xfer(const struct kw_device *dev, uint32_t tx)
{
    const struct xspi_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    wr32(c->base + DATA, tx & 0xFFu);
    while ((rd32(c->base + STATUS) & (ST_BUSY | ST_RXVALID)) != ST_RXVALID) {   /* the wire is idle after every byte, so the */
        kw_wdt_feed();                                                          /* chip select may change at any time */
        if (!--n) {
            wr32(c->base + CTRL, 0);    /* the only way to stop a byte that hangs */
            return KW_SPI_TIMEOUT;
        }
    }
    return rd32(c->base + DATA) & 0xFFu;
}

const struct kw_spi_ops xspi_api = {
    .init = xspi_init,
    .cs = xspi_cs,
    .xfer = xspi_xfer,
};
