/* Driver of the MODEL SPI controller "kw,placeholder-spi" (xspi.h): polled, words of 8 bits. The lock of the bus, held by
 * the class core around both operations, is the only lock it needs. */
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xspi.h>
#include "spi/xspi.h"

/* ---- configuration -------------------------------------------------------------------------------- */
/* Can this controller do what cfg asks for at all? Touches no register. */
static int xspi_can(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    const struct xspi_cfg *x = dev->cfg;

    if (cfg->bits != 8u || cfg->cs >= x->num_cs ||
        (cfg->mode & ~(uint32_t)(KW_SPI_CPHA | KW_SPI_CPOL | KW_SPI_CS_HIGH | KW_SPI_LSB_FIRST)) != 0u)
        return KW_ENOTSUP;
    return KW_OK;
}

/* Programs cfg if it is not in force. Mode, polarity and the number of the chip select settle while the chip select is
 * released: a chip never sees a clock edge at the moment it is selected. */
static int xspi_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    const struct xspi_cfg *x = dev->cfg;
    struct xspi_data *d = dev->data;
    uint32_t rate, half, div, sck = 0u, ctrl;

    if (!kw_spi_cfg_is_new(&d->bus, cfg))
        return KW_OK;
    rate = kw_clk_get_rate(&x->res.clk);
    half = rate / 2u + (rate & 1u);
    div = cfg->hz >= half ? 1u : (half - 1u) / cfg->hz + 1u;    /* rate / (2 x div) <= hz, without overflow for any hz */
    if (div <= 0x10000u)
        sck = rate / 2u / div;
    if (sck == 0u) {                                            /* no clock, or slower than CLKDIV can make */
        kw_spi_cfg_forget(&d->bus);
        return KW_EINVAL;
    }
    ctrl = XSPI_CTRL_EN | KW_FIELD_PREP(XSPI_CTRL_CS, cfg->cs);
    if ((cfg->mode & KW_SPI_CPHA) != 0u)
        ctrl |= XSPI_CTRL_CPHA;
    if ((cfg->mode & KW_SPI_CPOL) != 0u)
        ctrl |= XSPI_CTRL_CPOL;
    if ((cfg->mode & KW_SPI_LSB_FIRST) != 0u)
        ctrl |= XSPI_CTRL_LSBF;
    if ((cfg->mode & KW_SPI_CS_HIGH) != 0u)
        ctrl |= XSPI_CTRL_CSHIGH;
    d->ctrl = ctrl;
    d->byte_us = 100u + 16000000u / sck;                        /* 100 us and the time of two bytes */
    kw_reg_write32(x->res.base + XSPI_CLKDIV, div - 1u);
    kw_reg_write32(x->res.base + XSPI_CTRL, ctrl);
    return KW_OK;
}

/* ---- one phase ------------------------------------------------------------------------------------ */
/* Exchanges len bytes with the chip select asserted. tx NULL: FFh; rx NULL: what comes in is dropped. KW_ETIMEOUT: a byte
 * did not end. */
static int xspi_bytes(const struct kw_device *dev, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    const uintptr_t base = ((const struct xspi_cfg *)dev->cfg)->res.base;
    const struct xspi_data *d = dev->data;
    uint32_t i, v;
    int r;

    for (i = 0u; i < len; i++) {
        kw_reg_write32(base + XSPI_DATA, tx != NULL ? tx[i] : 0xFFu);
        if ((kw_reg_read32(base + XSPI_STATUS) & XSPI_STATUS_RXVALID) == 0u) {
            r = kw_reg_poll32(base + XSPI_STATUS, XSPI_STATUS_RXVALID, XSPI_STATUS_RXVALID, d->byte_us);
            if (r != KW_OK)
                return r;
        }
        v = kw_reg_read32(base + XSPI_DATA);
        if (rx != NULL)
            rx[i] = (uint8_t)v;
    }
    return KW_OK;
}

/* ---- operations ----------------------------------------------------------------------------------- */
static int xspi_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    const struct xspi_cfg *x = dev->cfg;
    const struct xspi_data *d = dev->data;
    uint32_t i;
    int r = xspi_can(dev, cfg);

    if (r == KW_OK)
        r = xspi_setup(dev, cfg);
    if (r != KW_OK)
        return r;
    kw_reg_write32(x->res.base + XSPI_CTRL, d->ctrl | XSPI_CTRL_CSON);
    for (i = 0u; i < n && r == KW_OK; i++)
        r = xspi_bytes(dev, bufs[i].tx, bufs[i].rx, bufs[i].len);
    kw_reg_write32(x->res.base + XSPI_CTRL, d->ctrl);           /* the chip select is released on every path */
    return r;
}

/* Lines of a phase as the field LINES: two flag bits, "2" and "4", in the lowest bits of `flags`. */
static uint32_t xspi_lines(uint32_t flags) { return (flags & 3u) == 3u ? 3u : flags & 3u; }

static int xspi_mem(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct xspi_cfg *x = dev->cfg;
    const struct xspi_data *d = dev->data;
    uint32_t a = xspi_lines(op->flags), l = xspi_lines((uint32_t)op->flags >> 2), clocks = 8u >> a, i, on;
    uint8_t addr[4];
    int r = xspi_can(dev, cfg);

    /* Dummy clocks are whole bytes of FFh on the lines of the address. */
    if (r != KW_OK || a > 2u || l > 2u || (1u << a) > x->lines || (1u << l) > x->lines || op->dummy % clocks != 0u ||
        ((a | l) != 0u && (cfg->mode & KW_SPI_LSB_FIRST) != 0u))
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    r = xspi_setup(dev, cfg);
    if (r != KW_OK)
        return r;
    on = d->ctrl | XSPI_CTRL_CSON;
    for (i = 0u; i < op->addr_len; i++)
        addr[i] = (uint8_t)(op->addr >> (8u * (op->addr_len - 1u - i)));
    kw_reg_write32(x->res.base + XSPI_CTRL, on);
    r = xspi_bytes(dev, &op->opcode, NULL, 1u);
    if (a != 0u && r == KW_OK)
        kw_reg_write32(x->res.base + XSPI_CTRL, on | KW_FIELD_PREP(XSPI_CTRL_LINES, a));
    if (r == KW_OK)
        r = xspi_bytes(dev, addr, NULL, op->addr_len);
    if (r == KW_OK)
        r = xspi_bytes(dev, NULL, NULL, op->dummy / clocks);
    if (op->len != 0u && r == KW_OK) {
        if ((a | l) != 0u)
            kw_reg_write32(x->res.base + XSPI_CTRL, on | KW_FIELD_PREP(XSPI_CTRL_LINES, l) |
                           (l != 0u && (op->flags & KW_SPI_MEM_OUT) == 0u ? XSPI_CTRL_IN : 0u));
        if ((op->flags & KW_SPI_MEM_OUT) != 0u)
            r = xspi_bytes(dev, op->data.out, NULL, op->len);
        else
            r = xspi_bytes(dev, NULL, op->data.in, op->len);
    }
    kw_reg_write32(x->res.base + XSPI_CTRL, d->ctrl);
    return r;
}

/* ---- life cycle ----------------------------------------------------------------------------------- */
static int xspi_resume(const struct kw_device *dev)
{
    const struct xspi_cfg *x = dev->cfg;
    struct xspi_data *d = dev->data;
    int r = kw_clk_enable(&x->res.clk);

    d->on = r == KW_OK;
    if (r != KW_OK)
        return r;
    kw_reg_write32(x->res.base + XSPI_CTRL, 0u);
    kw_spi_cfg_forget(&d->bus);
    return KW_OK;
}

static int xspi_probe(const struct kw_device *dev)
{
    kw_spi_bus_init(dev);
    return xspi_resume(dev);
}

static int xspi_suspend(const struct kw_device *dev)
{
    const struct xspi_cfg *x = dev->cfg;
    struct xspi_data *d = dev->data;
    int r = kw_spi_bus_lock(dev);                               /* waits for the running transfer */

    if (r != KW_OK)
        return r;
    if (d->on) {                                                /* it is off after a resume that failed */
        kw_reg_write32(x->res.base + XSPI_CTRL, 0u);
        (void)kw_clk_disable(&x->res.clk);
        d->on = 0u;
    }
    kw_spi_bus_unlock(dev);
    return KW_OK;
}

static void xspi_remove(const struct kw_device *dev) { (void)xspi_suspend(dev); }

const struct kw_spi_ops xspi_api = { .transfer = xspi_transfer, .mem = xspi_mem };

const struct kw_driver kw_drv_xspi = {
    .probe = xspi_probe, .remove = xspi_remove, .suspend = xspi_suspend, .resume = xspi_resume, .api = &xspi_api,
};
