/* kw-bl1: driver "xuart", class serial, for a PLACEHOLDER UART: the real IP is unknown, the registers are invented: data at 0,
 * status at 4 (bit 0 = byte received, bit 1 = transmitter idle, the last stop bit is out), divider at 8, control at 12 (bits 1:0 = receiver and
 * transmitter on). 8N1, no flow control. A real UART gets a driver of its own beside this one. In the build only when the
 * board names the UART as kw,recovery-uart. */
#include <kw/bl1.h>
#include <kw/drivers/serial.h>

enum { DATA = 0, STATUS = 4, DIVIDER = 8, CONTROL = 12 };

static void xuart_init(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n = TMO(1);

    wr32(c->base + DIVIDER, c->div);
    wr32(c->base + CONTROL, 3);
    while ((rd32(c->base + STATUS) & 1u) && --n)        /* noise, or the rest of a broken transfer: it would shift the */
        (void)rd32(c->base + DATA);                     /* next block by a byte */
}

static void xuart_flush(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    while (!(rd32(c->base + STATUS) & 2u) && --n)
        kw_wdt_feed();
}

static void xuart_putc(const struct kw_device *dev, uint32_t ch)
{
    const struct xuart_cfg *c = dev->cfg;

    xuart_flush(dev);                   /* no FIFO here: the next byte can only follow when the last one is out */
    wr32(c->base + DATA, ch);
}

static int xuart_getc(const struct kw_device *dev, uint32_t ms)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n;

    for (; ms; ms--) {
        kw_wdt_feed();                  /* once per millisecond of waiting */
        for (n = KW_POLLS_PER_MS; n; n--)
            if (rd32(c->base + STATUS) & 1u)
                return (int)(rd32(c->base + DATA) & 0xFFu);
    }
    return -1;
}

const struct kw_uart_ops xuart_api = {
    .init = xuart_init,
    .putc = xuart_putc,
    .flush = xuart_flush,
    .getc = xuart_getc,
};
