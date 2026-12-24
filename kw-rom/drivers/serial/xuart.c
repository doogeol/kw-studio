/* kw-rom: UART of the recovery stream, PLACEHOLDER: the real IP is unknown and the four registers are invented. A driver for
 * the real UART replaces this file; include/kw/drivers/serial.h says what the ROM relies on. */
#include <kw/rom.h>
#include <kw/drivers/serial.h>

enum { DATA = 0x00, STATUS = 0x04, DIVIDER = 0x08, CONTROL = 0x0C };
#define ST_RECEIVED 1u                  /* a byte waits in DATA */
#define ST_IDLE     2u                  /* the transmitter: nothing waits and the last stop bit is out */
#define CTL_ON      3u                  /* receiver and transmitter */

static void xuart_init(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(1);

    wr32(base + DIVIDER, c->div);
    wr32(base + CONTROL, CTL_ON);
    while ((rd32(base + STATUS) & ST_RECEIVED) && --n)  /* the rest of a broken transfer must not become the start of the */
        (void)rd32(base + DATA);                        /* next one */
}

static void xuart_flush(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(10);

    while (!(rd32(base + STATUS) & ST_IDLE) && --n)
        kw_wdt_feed();
}

static void xuart_putc(const struct kw_device *dev, uint32_t byte)
{
    const struct xuart_cfg *c = dev->cfg;

    xuart_flush(dev);                   /* no FIFO here: the next byte can only follow when the last one is out */
    if (rd32(c->base + STATUS) & ST_IDLE)       /* not after a wait that ended without it: serial.h, the byte is dropped */
        wr32(c->base + DATA, byte);
}

static int xuart_getc(const struct kw_device *dev, uint32_t ms)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n;

    for (; ms; ms--) {
        kw_wdt_feed();                 /* once per millisecond of waiting */
        for (n = KW_POLLS_PER_MS; n; n--)
            if (rd32(base + STATUS) & ST_RECEIVED)
                return (int)(rd32(base + DATA) & 0xFFu);
    }
    return -1;
}

const struct kw_uart_ops xuart_api = {
    .init = xuart_init, .putc = xuart_putc, .getc = xuart_getc, .flush = xuart_flush
};
