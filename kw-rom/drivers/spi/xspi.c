/* kw-rom: SPI controller, PLACEHOLDER: the real IP is unknown and the registers are invented. A driver for the real
 * controller replaces this file; include/kw/drivers/spi.h says what the ROM relies on. The unit has FIFOs, more data lines and
 * request lines for DMA: the ROM sends one byte at a time on one line and takes the byte that came in before the next. */
#include <kw/rom.h>
#include <kw/drivers/spi.h>

enum { CTRL = 0x00, CLKDIV = 0x04, DATA = 0x08, STATUS = 0x0C };        /* a write to DATA starts one byte */
#define CTRL_EN    1u                   /* 0: FIFOs empty, shift register stopped. Mode 0 and chip select 0 are zeros of CTRL */
#define CTRL_CSON  0x10000u             /* chip select active */
#define ST_BUSY    1u                   /* a byte is on the wire or waits for it */
#define ST_RXVALID 2u                   /* DATA holds what came in */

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
    uint32_t base = c->base, ms, n;

    wr32(base + DATA, tx & 0xFFu);
    for (ms = 10; ms; ms--) {
        kw_wdt_feed();                  /* once for each byte and each millisecond, not between two polls: a byte takes few */
        for (n = KW_POLLS_PER_MS; n; n--)       /* clocks, and a call there would make the read of an image slower */
            if ((rd32(base + STATUS) & (ST_BUSY | ST_RXVALID)) == ST_RXVALID)   /* so the wire is idle after every byte: */
                return rd32(base + DATA) & 0xFFu;                               /* the chip select may change at any time */
    }
    wr32(base + CTRL, 0);               /* the only way to stop a byte that hangs; it releases the chip select, too */
    return KW_SPI_TIMEOUT;
}

const struct kw_spi_ops xspi_api = { .init = xspi_init, .cs = xspi_cs, .xfer = xspi_xfer };
