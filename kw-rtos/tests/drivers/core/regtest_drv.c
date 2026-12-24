/* Driver of the synthetic test IP. It follows every rule of doc/drivers.md; the rule numbers below are those. */
#include "regtest.h"

/* Hardware bring-up for probe and resume: may run again and again, touches the hardware only. */
static int regtest_hw_init(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;

    if (kw_reg_read32(cfg->res.base + RT_ID) != RT_ID_VALUE)
        return KW_ENODEV;           /* not the expected IP: not an error */
    kw_reg_write32(cfg->res.base + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
    kw_reg_write32(cfg->res.base + RT_CTRL,
                   RT_CTRL_EN | RT_CTRL_IRQ_EN | KW_FIELD_PREP(RT_CTRL_DELAY, cfg->delay));
    return KW_OK;
}

static int regtest_isr(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);      /* rule 5: from reading the cause ... */
    uint32_t st = kw_reg_read32(cfg->res.base + RT_STATUS) & (RT_STATUS_DONE | RT_STATUS_ERR);

    if (st != 0u) {
        kw_reg_write32(cfg->res.base + RT_STATUS, st);  /* write 1 to clear: exactly the bits seen */
        d->irqs++;
        if (st & RT_STATUS_ERR)
            d->error = 1;
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);              /* ... until after the wake-up */
    return st != 0u;                /* 0: nothing to do: the core counts these */
}

static int regtest_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    int r;

    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (!kw_dev_is_ready(dev)) {            /* after taking the lock: suspend and remove take it too */
        kw_drv_mutex_unlock(&d->lock);
        return KW_ENODEV;
    }
    d->error = 0;
    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_update32(cfg->res.base + RT_CTRL, RT_CTRL_START | RT_CTRL_DMA_RX | RT_CTRL_DMA_TX,
                    (ctrl & (RT_CTRL_DMA_RX | RT_CTRL_DMA_TX)) | RT_CTRL_START);
    r = kw_drv_wait(&d->wait, dev, regtest_isr, timeout_us);
    if (r == KW_OK && d->error)
        r = KW_EIO;
    if (r != KW_OK) {
        /* Rule 7. Time-out or error: stop the operation and take its interrupt cause away, under
         * the handler's lock: a handler that is running has finished, one that comes later finds
         * nothing, so no late completion can end the NEXT wait. */
        uint32_t key = kw_drv_spin_lock(&d->irq_lock);

        kw_reg_clear32(cfg->res.base + RT_CTRL, RT_CTRL_EN);
        kw_reg_write32(cfg->res.base + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
        kw_reg_set32(cfg->res.base + RT_CTRL, RT_CTRL_EN);
        kw_drv_spin_unlock(&d->irq_lock, key);
    }
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int regtest_probe(const struct kw_device *dev)
{
    struct regtest_data *d = dev->data;

    kw_drv_mutex_init(&d->lock);            /* locks are created once, here, never in resume */
    return regtest_hw_init(dev);            /* the core switches the interrupt line on afterwards */
}

static void regtest_remove(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;

    if (kw_drv_mutex_lock(&d->lock) == KW_OK) {     /* rule 6: waits for an operation in progress */
        kw_reg_write32(cfg->res.base + RT_CTRL, 0u);
        kw_drv_mutex_unlock(&d->lock);
    }
}

static int regtest_write(struct kw_ofile *f, const void *buf, uint32_t len)
{
    const struct regtest_cfg *cfg = f->dev->cfg;

    kw_reg_write_rep32(cfg->res.base + RT_DATA, buf, len / 4u);
    return (int)(len & ~3u);
}

static int regtest_read(struct kw_ofile *f, void *buf, uint32_t len)
{
    const struct regtest_cfg *cfg = f->dev->cfg;

    kw_reg_read_rep32(cfg->res.base + RT_DATA, buf, len / 4u);
    return (int)(len & ~3u);
}

static int regtest_suspend(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);    /* waits for an operation in progress */

    if (r < 0)
        return r;
    if (kw_reg_read8(cfg->res.base + RT_BUSY8) & 1u)
        r = KW_EBUSY;                       /* started behind the driver's back: refuse */
    else
        kw_reg_clear32(cfg->res.base + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static const struct kw_test_ops regtest_ops = { regtest_run };

const struct kw_driver kw_drv_regtest = {
    .init = kw_drv_init_ok, .open = kw_drv_open_ok, .close = kw_drv_open_ok,
    .read = regtest_read, .write = regtest_write, .ioctl = kw_drv_ioctl_nosup,
    .probe = regtest_probe, .remove = regtest_remove,
    .suspend = regtest_suspend, .resume = regtest_hw_init,
    .isr = regtest_isr, .class_ops = &regtest_ops,
};

#if KW_CFG_DRIVER_MODULES
int kw_test_driver_register(const struct kw_driver *drv, uint32_t compat)   /* the class core of class "test" */
{
    return kw_driver_register(drv, compat);
}
#endif
