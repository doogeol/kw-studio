/* kw-rom: SPI controller, PLACEHOLDER: the real IP is unknown and the three registers are invented. A driver for the real
 * controller replaces this file; include/kw/drivers/spi.h says what the ROM relies on. */
#include <kw/rom.h>
#include <kw/drivers/spi.h>

enum { CONTROL = 0x00, DATA = 0x04, STATUS = 0x08 };    /* a write to DATA starts one byte */
#define CTL_ENABLE 1u
#define CTL_SELECT 2u                   /* chip select active */
#define ST_DONE    1u                   /* the byte is finished: DATA holds what came in */

static void xspi_init(const struct kw_device *dev)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, CTL_ENABLE);
}

static void xspi_cs(const struct kw_device *dev, uint32_t on)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CONTROL, on ? CTL_ENABLE | CTL_SELECT : CTL_ENABLE);
}

static uint32_t xspi_xfer(const struct kw_device *dev, uint32_t tx)
{
    const struct xspi_cfg *c = dev->cfg;
    uint32_t base = c->base, ms, n;

    wr32(base + DATA, tx & 0xFFu);
    for (ms = 10; ms; ms--) {
        kw_wdt_feed();                  /* once for each byte and each millisecond, not between two polls: a byte takes few */
        for (n = KW_POLLS_PER_MS; n; n--)       /* clocks, and a call there would make the read of an image slower */
            if (rd32(base + STATUS) & ST_DONE)
                return rd32(base + DATA) & 0xFFu;
    }
    return KW_SPI_TIMEOUT;
}

const struct kw_spi_ops xspi_api = { .init = xspi_init, .cs = xspi_cs, .xfer = xspi_xfer };
