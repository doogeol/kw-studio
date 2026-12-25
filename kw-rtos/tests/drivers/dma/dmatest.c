/* See dmatest.h. */
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/reg.h>
#include <kw/dtcfg/dmatest.h>
#include "dmatest.h"
#include "devicetree_generated.h"
#include "dmadev_model.h"               /* the registers */

#define BASE KW_DT_DMADEV0_REG_BASE     /* a node of its own, so that a test can drive the peripheral without this driver */

uint32_t dmatest_claims;
int dmatest_blind;

/* The lock of the controller is held. The status is not kept: kw_dma_stop() returns it. */
static void dmatest_done(void *arg, int status)
{
    const struct kw_device *dev = arg;
    struct dmatest_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);

    (void)status;
    d->callbacks++;
    kw_drv_wake(&d->wait);
    kw_drv_spin_unlock(&d->irq_lock, key);
}

static int dmatest_isr(const struct kw_device *dev)
{
    struct dmatest_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    uint32_t st = kw_reg_read32(BASE + DMADEV_STATUS) & DMADEV_STATUS_ERR;

    if (st != 0u) {
        kw_reg_write32(BASE + DMADEV_STATUS, st);
        d->dev_status = KW_EIO;
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);
    return st != 0u;
}

/* What kw_drv_wait() polls when it cannot block, and its last look. */
static int dmatest_service(const struct kw_device *dev)
{
    const struct dmatest_cfg *cfg = dev->cfg;
    int n = dmatest_blind ? 0 : kw_dma_poll(cfg->dma);      /* before the own lock is taken */

    return dmatest_isr(dev) | n;
}

static int dmatest_read(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left)
{
    const struct dmatest_cfg *cfg = dev->cfg;
    struct dmatest_data *d = dev->data;
    uint32_t len = 4u * units, size = KW_DMA_SIZE(len), key;
    struct kw_dma_xfer x = { .src = BASE + DMADEV_DATA, .len = len, .dir = KW_DMA_DEV_TO_MEM, .width = 4 };
    int r, s;

    *left = len;
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    r = kw_drv_mutex_lock(&d->lock);
    if (r != KW_OK)
        return r;
    if (!kw_dev_is_ready(dev)) {
        r = KW_ENODEV;
        goto unlock;
    }
    if (cfg->dma == NULL || d->dma_dead || kw_dma_map(buf, size, KW_DMA_FROM_DEVICE, &x.dst) != KW_OK) {
        r = KW_ENOTSUP;                         /* a real driver moves the data itself now */
        goto unlock;
    }
    d->bus = x.dst;
    x.burst = d->burst;
    d->dev_status = KW_EIO;                     /* woken by nobody known: not a success */
    kw_drv_wait_prepare(&d->wait, dev);
    r = kw_dma_start(cfg->dma, cfg->dma_dev_chan, &x);
    if (r == KW_OK) {
        kw_reg_set32(BASE + DMADEV_CTRL, DMADEV_CTRL_RX_REQ);       /* after the start */
        r = kw_drv_wait(&d->wait, dev, dmatest_service, timeout_us);
        key = kw_drv_spin_lock(&d->irq_lock);
        kw_reg_clear32(BASE + DMADEV_CTRL, DMADEV_CTRL_RX_REQ);
        kw_drv_spin_unlock(&d->irq_lock, key);
        s = kw_dma_stop(cfg->dma, cfg->dma_dev_chan, left);         /* not under irq_lock; no callback after this */
        if (s == KW_ETIMEOUT) {
            /* It did not confirm the stop. The request is off and stays so: buf goes back. The channel does, too, and no
             * callback of it comes any more. */
            d->dma_dead = 1u;
            d->claimed &= (uint8_t)~DMATEST_DEV;
            (void)kw_dma_release(cfg->dma, cfg->dma_dev_chan);
            r = KW_EIO;
        } else if (s != KW_OK)
            r = s;                              /* the controller reported an error */
        else if (*left == 0u)
            r = KW_OK;                          /* complete, whatever the wait said */
        else if (r == KW_OK)
            r = d->dev_status;                  /* woken by dmatest_isr() for a reason of the peripheral */
    }
    kw_dma_unmap(buf, size, KW_DMA_FROM_DEVICE, x.dst);
unlock:
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

/* ---- life cycle ---- */
static void dmatest_give_back(const struct kw_device *dev)
{
    const struct dmatest_cfg *cfg = dev->cfg;
    struct dmatest_data *d = dev->data;

    if (d->claimed & DMATEST_DEV)
        (void)kw_dma_release(cfg->dma, cfg->dma_dev_chan);
    if (d->claimed & DMATEST_MEM)
        (void)kw_dma_release(cfg->dma, cfg->dma_mem_chan);
    d->claimed = 0u;
}

static int dmatest_probe(const struct kw_device *dev)
{
    const struct dmatest_cfg *cfg = dev->cfg;
    struct dmatest_data *d = dev->data;
    int r = KW_OK;

    kw_drv_mutex_init(&d->lock);
    if (cfg->dma == NULL)
        return KW_OK;                           /* a board without a controller: the device works without DMA */
    if (dmatest_claims & DMATEST_DEV) {
        r = kw_dma_request(cfg->dma, cfg->dma_dev_chan, cfg->dma_dev_req, dmatest_done, (void *)(uintptr_t)dev);
        if (r != KW_OK)
            return r;                           /* a mistake in the description: the device fails where one sees it */
        d->claimed |= DMATEST_DEV;
        d->burst = (uint8_t)kw_dma_burst(cfg->dma, 4u, DMATEST_DEPTH / 2u);
        kw_reg_write32(BASE + DMADEV_CTRL, KW_FIELD_PREP(DMADEV_CTRL_THRESHOLD, d->burst));
    }
    if (dmatest_claims & DMATEST_MEM) {
        r = kw_dma_request(cfg->dma, cfg->dma_mem_chan, cfg->dma_mem_req, NULL, NULL);
        if (r != KW_OK)
            dmatest_give_back(dev);
        else
            d->claimed |= DMATEST_MEM;
    }
    return r;
}

/* The mutex: an operation that runs ends first. The same in remove(). */
static int dmatest_suspend(const struct kw_device *dev)
{
    struct dmatest_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);

    if (r == KW_OK)
        kw_drv_mutex_unlock(&d->lock);
    return r;
}

static void dmatest_remove(const struct kw_device *dev)
{
    if (dmatest_suspend(dev) == KW_OK)
        dmatest_give_back(dev);
}

const struct kw_test_ops dmatest_api = { .read = dmatest_read };

const struct kw_driver kw_drv_dmatest = {
    .isr = dmatest_isr, .probe = dmatest_probe, .remove = dmatest_remove, .suspend = dmatest_suspend, .api = &dmatest_api,
};
