/* kw-bl1: driver "xspi", class spi, for a PLACEHOLDER SPI controller: the real IP is unknown, the registers are invented:
 * control at 0 (bit 0 on, bit 1 chip select active), data at 4, status at 8 (bit 0 = byte exchanged). Mode 0, one byte at a
 * time. A real controller gets a driver of its own beside this one. */
#include <kw/bl1.h>
#include <kw/drivers/spi.h>

enum { CONTROL = 0, DATA = 4, STATUS = 8 };

static void xspi_init(const struct kw_device *dev)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, 1);
}

static void xspi_cs(const struct kw_device *dev, uint32_t on)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, on ? 3u : 1u);
}

static uint32_t xspi_xfer(const struct kw_device *dev, uint32_t tx)
{
    const struct xspi_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    wr32(c->base + DATA, tx & 0xFFu);
    while (!(rd32(c->base + STATUS) & 1u)) {
        kw_wdt_feed();
        if (!--n)
            return KW_SPI_TIMEOUT;
    }
    return rd32(c->base + DATA) & 0xFFu;
}

const struct kw_spi_ops xspi_api = {
    .init = xspi_init,
    .cs = xspi_cs,
    .xfer = xspi_xfer,
};
