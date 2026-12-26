/* Driver of the MODEL SPI controller "kw,placeholder-qspi" (xqspi.h): the hardware runs a whole command of a memory chip.
 * Long data phases go by DMA if the devicetree names a channel, the rest by a loop over the FIFO. The lock of the bus, held by
 * the class core around the operations, guards everything but the interrupt cause. */
#include <kw/drivers/clock.h>
#include "spi/xqspi.h"

/* ---- interrupt ------------------------------------------------------------------------------------ */
/* The one cause that is used: a FIFO access that could not be served while DMA runs (burst and threshold apart, wrong request
 * line). It wakes the thread at once instead of at the time-out. ERR stays set, so that the command cannot end with KW_OK;
 * the end of the failed command clears it under the same lock, so no handler of this command reaches the next one. */
static int xqspi_isr(const struct kw_device *dev)
{
#if XQSPI_ANY_DMA
    const uintptr_t base = ((const struct xqspi_cfg *)dev->cfg)->res.base;
    struct xqspi_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int hit;

    if (d->on == 0u) {          /* the lines go off behind suspend(): an entry that began before finds a block without a clock */
        kw_drv_spin_unlock(&d->lock, key);
        return 1;
    }
    hit = (kw_reg_read32(base + XQSPI_STATUS) & XQSPI_STATUS_ERR) != 0u;
    if (hit) {
        kw_reg_write32(base + XQSPI_CTRL, d->ctrl & ~XQSPI_CTRL_ERRIE);     /* the line falls */
        kw_drv_wake(&d->dma.wait);
    }
    kw_drv_spin_unlock(&d->lock, key);
    return hit;
#else
    (void)dev;                                                  /* no cause is ever enabled */
    return 0;
#endif
}

#if XQSPI_ANY_DMA
/* What a wait polls where no interrupt can come. */
static int xqspi_service(const struct kw_device *dev)
{
    const struct xqspi_data *d = dev->data;
    int n = kw_dma_poll(d->dma.dma);

    return xqspi_isr(dev) | n;
}
#endif

/* ---- configuration -------------------------------------------------------------------------------- */
/* Programs cfg, which is not in force. No command runs. The chip select of a flash is refused before anything changes. */
static __attribute__((noinline)) int xqspi_new_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    const struct xqspi_cfg *x = dev->cfg;
    struct xqspi_data *d = dev->data;
    uint32_t rate, half, div, sck = 0u, ctrl;
    int r;

    rate = kw_clk_get_rate(&x->res.clk);
    half = rate / 2u + (rate & 1u);
    div = cfg->hz >= half ? 1u : (half - 1u) / cfg->hz + 1u;    /* rate / (2 x div) <= hz, without overflow for any hz */
    if (div <= 0x10000u)
        sck = rate / 2u / div;
    if (sck < 16u) {                                            /* no clock, slower than CLKDIV can make, or so slow that the
                                                                 * time limit of a piece by DMA does not fit 32 bits */
        kw_spi_cfg_forget(&d->bus);
        return KW_EINVAL;
    }
    ctrl = XQSPI_CTRL_EN | (XQSPI_ANY_DMA ? XQSPI_CTRL_ERRIE : 0u) | (cfg->mode != KW_SPI_MODE_0 ? XQSPI_CTRL_MODE3 : 0u) |
           KW_FIELD_PREP(XQSPI_CTRL_CS, cfg->cs);
    r = KW_SPI_ISSUE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XQSPI_CTRL_CS, ctrl));
    if (r != KW_OK)
        return r;
    d->ctrl = ctrl;
    d->byte_us = 100u + 16000000u / sck;                        /* 100 us and the time of two bytes */
    kw_reg_write32(x->res.base + XQSPI_CLKDIV, div - 1u);
    kw_reg_write32(x->res.base + XQSPI_CTRL, d->ctrl);
    return KW_OK;
}

static int xqspi_setup(const struct kw_device *dev, const struct kw_spi_config *cfg)
{
    struct xqspi_data *d = dev->data;

    if (!kw_spi_cfg_is_new(&d->bus, cfg))
        return KW_OK;
    return xqspi_new_setup(dev, cfg);
}

/* ---- operations ----------------------------------------------------------------------------------- */
/* Only memory chips sit on this bus. */
static int xqspi_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    (void)dev; (void)cfg; (void)bufs; (void)n;
    return KW_ENOTSUP;
}

static int xqspi_mem(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct xqspi_cfg *x = dev->cfg;
    const uintptr_t base = x->res.base;
    struct xqspi_data *d = dev->data;
    /* Lines of address and data as the fields of CMD; both flags of a phase set make 3, which no controller has. */
    uint32_t a = op->flags & 3u, l = ((uint32_t)op->flags >> 2) & 3u, out = op->flags & KW_SPI_MEM_OUT;
    uint32_t go, limit, len = op->len, k, bit;
    const uint8_t *tx = out != 0u ? op->data : NULL;
    uint8_t *rx = out != 0u ? NULL : op->data;
#if XQSPI_ANY_DMA
    struct kw_spi_dma_job j;
    uint32_t n, key;
#endif
    int r;

    if (cfg->bits != 8u || cfg->cs >= x->num_cs || (cfg->mode != KW_SPI_MODE_0 && cfg->mode != KW_SPI_MODE_3) ||
        a == 3u || l == 3u || a > d->lines || l > d->lines || op->dummy > KW_FIELD_MAX(XQSPI_CMD_DUMMY) ||
        (op->addr_len != 0u && op->addr_len != 3u && op->addr_len != 4u))
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    r = KW_SPI_HELD(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs);
    if (r == KW_OK)
        r = xqspi_setup(dev, cfg);
    if (r == KW_OK)
        r = KW_SPI_ISSUE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XQSPI_CTRL_CS, d->ctrl)); /* as the hardware has it */
    if (r != KW_OK)
        return r;
    limit = d->byte_us * (d->depth + 16u);                      /* of every poll: a full FIFO, and the up to 71 clocks before the
                                                                 * first data byte */
    kw_reg_write32(base + XQSPI_STATUS, XQSPI_STATUS_DONE | XQSPI_STATUS_ERR);
    kw_reg_write32(base + XQSPI_ADDR, op->addr);
    kw_reg_write32(base + XQSPI_LEN, len);
    go = XQSPI_CMD_GO | op->opcode | KW_FIELD_PREP(XQSPI_CMD_ADDRLEN, op->addr_len != 0u ? op->addr_len - 2u : 0u) |
         KW_FIELD_PREP(XQSPI_CMD_ALINES, a) | KW_FIELD_PREP(XQSPI_CMD_DLINES, l) | (out != 0u ? XQSPI_CMD_DIROUT : 0u) |
         KW_FIELD_PREP(XQSPI_CMD_DUMMY, op->dummy);
#if XQSPI_ANY_DMA
    j.tx = tx;
    j.rx = rx;
    j.len = len;
    j.reg = (uint32_t)base + XQSPI_DATA;
    j.sides = out != 0u ? KW_SPI_DMA_TX : KW_SPI_DMA_RX;
    while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) {         /* the channel runs before the command starts */
        kw_reg_write32(base + XQSPI_FIFOCFG, KW_FIELD_PREP(XQSPI_FIFOCFG_THR, d->dma.burst) | XQSPI_FIFOCFG_DMAEN);
        if (go != 0u)
            kw_reg_write32(base + XQSPI_CMD, go);
        go = 0u;                                                /* later pieces: the command runs, its clock was pausing */
        /* 1 ms and twice the time on the wire. */
        r = kw_drv_wait(&d->dma.wait, dev, xqspi_service, 1000u + n * (d->byte_us - 99u));
        kw_reg_write32(base + XQSPI_FIFOCFG, 0u);
        r = kw_spi_dma_end(&d->dma, &j, r);
        if (r != KW_OK)
            goto fail;
    }
    tx = j.tx;                                                  /* the tail, or everything */
    rx = j.rx;
    len = j.len;
#endif
    if (go != 0u)
        kw_reg_write32(base + XQSPI_CMD, go);
    bit = out != 0u ? XQSPI_STATUS_TXNF : XQSPI_STATUS_RXNE;
    while (len != 0u) {
        k = KW_FIELD_GET(XQSPI_STATUS_LVL, kw_reg_read32(base + XQSPI_STATUS));
        if (out != 0u)
            k = d->depth - k;                                   /* a dead bus reads as ones and gives a large number: the loop
                                                                 * ends at len, the poll of DONE finds the fault */
        if (k == 0u) {
            r = kw_reg_poll32(base + XQSPI_STATUS, bit, bit, limit);
            if (r != KW_OK)
                goto fail;
            continue;
        }
        if (k > len)
            k = len;
        len -= k;
        if (out != 0u) {
            while (k-- != 0u)
                kw_reg_write32(base + XQSPI_DATA, *tx++);
        } else {
            while (k-- != 0u)
                *rx++ = (uint8_t)kw_reg_read32(base + XQSPI_DATA);
        }
    }
    /* The end on the wire. With ERR set the result is never KW_OK. */
    r = kw_reg_poll32(base + XQSPI_STATUS, XQSPI_STATUS_DONE | XQSPI_STATUS_ERR, XQSPI_STATUS_DONE, limit);
    if (r == KW_OK)
        return KW_OK;
fail:
#if XQSPI_ANY_DMA
    key = kw_drv_spin_lock(&d->lock);
#endif
    kw_reg_write32(base + XQSPI_CMD, XQSPI_CMD_ABORT);          /* chip select released, FIFO empty */
#if XQSPI_ANY_DMA
    kw_reg_write32(base + XQSPI_STATUS, XQSPI_STATUS_ERR);
    kw_reg_write32(base + XQSPI_CTRL, d->ctrl);                 /* the handler may have switched ERRIE off */
    kw_drv_spin_unlock(&d->lock, key);
#endif
    return r;
}

/* ---- life cycle ----------------------------------------------------------------------------------- */
static void xqspi_off(const struct kw_device *dev)
{
    const struct xqspi_cfg *x = dev->cfg;
    struct xqspi_data *d = dev->data;

#if XQSPI_ANY_DMA
    uint32_t key;
#endif

    if (d->on == 0u)
        return;
#if XQSPI_ANY_DMA
    key = kw_drv_spin_lock(&d->lock);
#endif
    kw_reg_write32(x->res.base + XQSPI_CTRL, 0u);
    d->on = 0u;
#if XQSPI_ANY_DMA
    kw_drv_spin_unlock(&d->lock, key);
#endif
    (void)kw_clk_disable(&x->res.clk);
}

static int xqspi_resume(const struct kw_device *dev)
{
    const struct xqspi_cfg *x = dev->cfg;
    struct xqspi_data *d = dev->data;
    uint32_t caps;
    int r = KW_SPI_LIFE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_SPI_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&x->res.clk);
    d->on = r == KW_OK;
    if (r != KW_OK)
        return r;
    kw_reg_write32(x->res.base + XQSPI_CTRL, 0u);
    kw_reg_write32(x->res.base + XQSPI_CMD, XQSPI_CMD_ABORT);
    kw_reg_write32(x->res.base + XQSPI_FIFOCFG, 0u);
    caps = kw_reg_read32(x->res.base + XQSPI_CAPS);
    d->depth = (uint8_t)KW_FIELD_GET(XQSPI_CAPS_DEPTH, caps);
    d->lines = (uint8_t)KW_FIELD_GET(XQSPI_CAPS_LINES, caps);
    kw_spi_cfg_forget(&d->bus);
    if (d->depth < 4u || d->depth > 32u) {                      /* no such controller answers here */
        xqspi_off(dev);
        return KW_EIO;
    }
    return KW_OK;
}

static int xqspi_probe(const struct kw_device *dev)
{
    int r = KW_SPI_LIFE(XQSPI_ANY_FLASH_CS, dev, ((const struct xqspi_cfg *)dev->cfg)->flash_cs, KW_SPI_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_spi_bus_init(dev);
    r = xqspi_resume(dev);
#if XQSPI_ANY_DMA
    if (r == KW_OK) {
        const struct xqspi_cfg *x = dev->cfg;
        struct xqspi_data *d = dev->data;
        uint32_t chan = x->dma_chan | (uint32_t)x->dma_req << 8;            /* one channel for both directions */

        r = kw_spi_dma_init(&d->dma, x->dma, chan, chan, d->depth, x->dma_min);
        if (r != KW_OK)
            xqspi_off(dev);
    }
#endif
    return r;
}

static int xqspi_suspend(const struct kw_device *dev)
{
    int r = KW_SPI_LIFE(XQSPI_ANY_FLASH_CS, dev, ((const struct xqspi_cfg *)dev->cfg)->flash_cs, KW_SPI_LIFE_STOP);

    if (r == KW_OK)
        r = kw_spi_bus_lock(dev);                               /* waits for the running command */
    if (r != KW_OK)
        return r;
    xqspi_off(dev);                                             /* it is off already after a resume that failed */
    kw_spi_bus_unlock(dev);
    return KW_OK;
}

static void xqspi_remove(const struct kw_device *dev)
{
    if (xqspi_suspend(dev) != KW_OK)
        return;
#if XQSPI_ANY_DMA
    kw_spi_dma_exit(&((struct xqspi_data *)dev->data)->dma);    /* no transfer runs or can start any more */
#endif
}

const struct kw_spi_ops xqspi_api = { .transfer = xqspi_transfer, .mem = xqspi_mem };

const struct kw_driver kw_drv_xqspi = {
    .isr = xqspi_isr, .probe = xqspi_probe, .remove = xqspi_remove, .suspend = xqspi_suspend, .resume = xqspi_resume,
    .api = &xqspi_api,
};
