/* Driver of the APB UART of Arm's Cortex-M System Design Kit (registers: cmsdk_uart.h). 8 data bits, no parity, 1 stop bit,
 * no flow control: the block has nothing else.
 *
 * Two things differ from what the class describes, and are made up for here:
 *   - A request is raised by an EVENT, the transmit buffer becoming free or a byte arriving, and stays until it is cleared.
 *     Switching the transmit interrupt on while the buffer is free raises none, so tx_irq() starts the ring itself. A byte
 *     that waits when the receive interrupt goes on raises none either, so rx_irq() asks for a run of the handler, and the
 *     handler looks at the receive buffer as well as at the requests.
 *   - Receive and transmit have a line each. One run of the handler serves what it finds, for both lines. */
#include "serial/cmsdk_uart.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/cmsdk_uart.h>
#include <kw/kw.h>

#define FRAME_BITS 10u                      /* start, 8 data, stop */

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct cmsdk_uart_cfg *)dev->cfg)->res.base; }

/* ---- operations of the class: the port lock is held ------------------------------------------------ */
static uint32_t cmsdk_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf, uint32_t len)
{
    struct cmsdk_uart_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t n;

    for (n = 0; n < len && (kw_reg_read32(base + CMSDK_UART_STATE) & CMSDK_UART_ST_TXFULL) == 0u; n++)
        kw_reg_write32(base + CMSDK_UART_DATA, buf[n]);
    if (n != 0u && d->port.panic == 0u)     /* the output of a fault asks the kernel for nothing */
        d->written = (uint32_t)kw_tick_get();
    return n;
}

static uint32_t cmsdk_uart_fifo_read(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status)
{
    uintptr_t base = base_of(dev);
    uint32_t n = 0, lost = 0, st;

    while (n < len && lost == 0u && ((st = kw_reg_read32(base + CMSDK_UART_STATE)) & CMSDK_UART_ST_RXFULL) != 0u) {
        lost = st & CMSDK_UART_ST_RXOVR;    /* the byte that waits has taken the place of an older one */
        if (lost != 0u)
            kw_reg_write32(base + CMSDK_UART_STATE, CMSDK_UART_ST_RXOVR);
        buf[n++] = (uint8_t)kw_reg_read32(base + CMSDK_UART_DATA);
    }
    *status = lost != 0u ? KW_UART_RX_OVERRUN : 0u;
    return n;
}

static int cmsdk_uart_configure(const struct kw_device *dev, const struct kw_uart_config *c)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t rate, div, got, irqs;

    if (c->data_bits != 8u || c->parity != KW_UART_PARITY_NONE || c->stop_bits != 1u || c->flow != KW_UART_FLOW_NONE)
        return KW_ENOTSUP;
    if (c->baud == 0u)
        return KW_EINVAL;
    rate = kw_clk_get_rate(&cfg->res.clk);
    div = (rate + c->baud / 2u) / c->baud;  /* to nearest; no overflow for clocks below 2^31 Hz */
    if (div < CMSDK_UART_BAUDDIV_MIN || div > CMSDK_UART_BAUDDIV_MAX)
        return KW_EINVAL;
    got = rate / div;
    if ((got > c->baud ? got - c->baud : c->baud - got) > c->baud / 100u * 3u)
        return KW_EINVAL;

    irqs = kw_reg_read32(base + CMSDK_UART_CTRL) & (CMSDK_UART_CTRL_TXIE | CMSDK_UART_CTRL_RXIE);
    kw_reg_write32(base + CMSDK_UART_CTRL, 0u);
    kw_reg_write32(base + CMSDK_UART_BAUDDIV, div);
    kw_reg_write32(base + CMSDK_UART_CTRL, CMSDK_UART_CTRL_TXEN | CMSDK_UART_CTRL_RXEN | irqs);
    return KW_OK;
}

static void irq_switch(const struct kw_device *dev, uint32_t enable, uint32_t request, int on)
{
    uintptr_t base = base_of(dev);

    kw_reg_update32(base + CMSDK_UART_CTRL, enable, on ? enable : 0u);
    if (!on)
        kw_reg_write32(base + CMSDK_UART_INT, request);
}

static void cmsdk_uart_rx_irq(const struct kw_device *dev, int on)
{
    irq_switch(dev, CMSDK_UART_CTRL_RXIE, CMSDK_UART_INT_RX, on);
    if (on && (kw_reg_read32(base_of(dev) + CMSDK_UART_STATE) & CMSDK_UART_ST_RXFULL) != 0u)
        kw_serial_rx_start(dev);            /* it came before the interrupt was on: no request */
}

static void cmsdk_uart_tx_irq(const struct kw_device *dev, int on)
{
    irq_switch(dev, CMSDK_UART_CTRL_TXIE, CMSDK_UART_INT_TX, on);
    if (on)
        kw_serial_tx_start(dev);            /* a free buffer raises no request: the first bytes go from here */
}

/* The block does not show when its shift register is empty. The last byte has waited for one frame at most and needs one
 * itself: with a free buffer, two frames after it was written nothing is left. */
static int cmsdk_uart_tx_idle(const struct kw_device *dev)
{
    const struct cmsdk_uart_data *d = dev->data;

    return (kw_reg_read32(base_of(dev) + CMSDK_UART_STATE) & CMSDK_UART_ST_TXFULL) == 0u &&
           (uint32_t)kw_tick_get() - d->written > 2u * FRAME_BITS * KW_CFG_TICK_HZ / d->port.cfg.baud + 1u;
}

/* ---- interrupt ------------------------------------------------------------------------------------- */
static int cmsdk_uart_isr(const struct kw_device *dev)
{
    struct cmsdk_uart_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t st = kw_reg_read32(base + CMSDK_UART_INT) & (CMSDK_UART_INT_TX | CMSDK_UART_INT_RX);
    int rx, work;

    kw_reg_write32(base + CMSDK_UART_INT, st);      /* first: an event from here on raises the request again */
    rx = (st & CMSDK_UART_INT_RX) != 0u ||          /* or a byte without a request, see rx_irq(). With RXIE off it is not */
         ((kw_reg_read32(base + CMSDK_UART_CTRL) & CMSDK_UART_CTRL_RXIE) != 0u &&       /* for the handler */
          (kw_reg_read32(base + CMSDK_UART_STATE) & CMSDK_UART_ST_RXFULL) != 0u);
    work = st != 0u || rx || d->owed != 0u; /* without `owed` the driver core would take a busy port for a storm */
    d->owed = rx && (st & CMSDK_UART_INT_TX) != 0u;
    if (rx)
        kw_serial_rx_service(dev);
    if ((st & CMSDK_UART_INT_TX) != 0u)
        kw_serial_tx_service(dev);
    return work;
}

/* Milliseconds that suspend and remove give the last bytes: what tx_idle() asks for at the baud rate in force, two frames
 * and two ticks, and the ticks that have begun already. */
static uint32_t idle_limit_ms(const struct kw_device *dev)
{
    const struct cmsdk_uart_data *d = dev->data;

    return 2u * FRAME_BITS * 1000u / d->port.cfg.baud + 4000u / KW_CFG_TICK_HZ + 2u;
}

/* ---- life cycle ------------------------------------------------------------------------------------ */
static void cmsdk_uart_off(const struct kw_device *dev)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    struct cmsdk_uart_data *d = dev->data;

    kw_reg_write32(cfg->res.base + CMSDK_UART_CTRL, 0u);
    kw_reg_write32(cfg->res.base + CMSDK_UART_INT, CMSDK_UART_INT_ALL);
    (void)kw_clk_disable(&cfg->res.clk);
    d->on = 0;
}

static int cmsdk_uart_probe(const struct kw_device *dev)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    struct cmsdk_uart_data *d = dev->data;
    struct kw_uart_config c = {
        .baud = cfg->baud, .data_bits = 8, .parity = KW_UART_PARITY_NONE, .stop_bits = 1, .flow = KW_UART_FLOW_NONE,
    };
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_init(dev, &c);
    if (r < 0)
        cmsdk_uart_off(dev);
    return r;
}

static int cmsdk_uart_resume(const struct kw_device *dev)
{
    const struct cmsdk_uart_cfg *cfg = dev->cfg;
    struct cmsdk_uart_data *d = dev->data;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r < 0)
        return r;
    d->on = 1;
    r = kw_serial_port_resume(dev);
    if (r < 0)
        cmsdk_uart_off(dev);
    return r;
}

static int cmsdk_uart_suspend(const struct kw_device *dev)
{
    struct cmsdk_uart_data *d = dev->data;
    uint32_t i, limit;

    if (d->on == 0u)                        /* off already: remove() after a resume() that failed */
        return KW_OK;
    kw_serial_port_stop(dev);
    limit = idle_limit_ms(dev);
    for (i = 0; i < limit && !cmsdk_uart_tx_idle(dev); i++)
        kw_drv_sleep(1000);                 /* the last bytes; a line that stands still must not keep the system awake */
    cmsdk_uart_off(dev);
    return KW_OK;
}

static void cmsdk_uart_remove(const struct kw_device *dev) { (void)cmsdk_uart_suspend(dev); }

const struct kw_serial_ops cmsdk_uart_api = {
    .fifo_fill = cmsdk_uart_fifo_fill, .fifo_read = cmsdk_uart_fifo_read, .configure = cmsdk_uart_configure,
    .rx_irq = cmsdk_uart_rx_irq, .tx_irq = cmsdk_uart_tx_irq, .tx_idle = cmsdk_uart_tx_idle,
};

const struct kw_driver kw_drv_cmsdk_uart = {
    .isr = cmsdk_uart_isr, .probe = cmsdk_uart_probe, .remove = cmsdk_uart_remove, .suspend = cmsdk_uart_suspend,
    .resume = cmsdk_uart_resume, .api = &cmsdk_uart_api,
};
