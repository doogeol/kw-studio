/* Driver of the lamp of doc/drivers/model.md. The hardware is INVENTED. */
#include "doclamp.h"
#include <kw/dtcfg/doclamp.h>
#include <kw/reg.h>

/* doc:begin driver */
#define LAMP_ID     0x0u                                    /* RO: LAMP_ID_VALUE */
#define LAMP_ID_VALUE   0x4C414D50u
#define LAMP_LEVEL  0x4u                                    /* RW */

static int doclamp_set(const struct kw_device *dev, uint32_t level)
{
    const struct doclamp_cfg *cfg = dev->cfg;               /* const, from the devicetree */
    struct doclamp_data *d = dev->data;                     /* RAM of this device */
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (!kw_dev_is_ready(dev))                              /* asked again under the lock that suspend takes */
        r = KW_ENODEV;
    else if (level > cfg->max_level)
        r = KW_EINVAL;
    else
        kw_reg_write32(cfg->res.base + LAMP_LEVEL, level);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int doclamp_hw_init(const struct kw_device *dev)     /* probe and resume: the hardware only */
{
    const struct doclamp_cfg *cfg = dev->cfg;

    if (kw_reg_read32(cfg->res.base + LAMP_ID) != LAMP_ID_VALUE)
        return KW_ENODEV;                                   /* no such hardware: not an error */
    kw_reg_write32(cfg->res.base + LAMP_LEVEL, 0u);
    return KW_OK;
}

static int doclamp_probe(const struct kw_device *dev)
{
    kw_drv_mutex_init(&((struct doclamp_data *)dev->data)->lock);
    return doclamp_hw_init(dev);
}

static int doclamp_suspend(const struct kw_device *dev)
{
    const struct doclamp_cfg *cfg = dev->cfg;
    struct doclamp_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);                    /* waits for an operation in progress */

    if (r < 0)
        return r;
    kw_reg_write32(cfg->res.base + LAMP_LEVEL, 0u);
    kw_drv_mutex_unlock(&d->lock);
    return KW_OK;
}

static void doclamp_remove(const struct kw_device *dev) { (void)doclamp_suspend(dev); }

const struct kw_test_ops doclamp_api = { .set = doclamp_set };      /* no .get: this lamp cannot be read */

const struct kw_driver kw_drv_doclamp = {                   /* the life of a device; nothing of it is in the call path */
    .probe = doclamp_probe, .remove = doclamp_remove, .suspend = doclamp_suspend, .resume = doclamp_hw_init,
    .api = &doclamp_api,
};
/* doc:end driver */
