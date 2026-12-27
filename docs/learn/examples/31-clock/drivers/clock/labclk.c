#include <kw/drivers/clock.h>
#include "labclk.h"

static int probe(const struct kw_device *dev)
{
    const struct labclk_cfg *cfg = dev->cfg;
    return cfg->hz != 0 ? KW_OK : KW_EINVAL;
}

static int gate(const struct kw_device *dev, uint32_t id, int on)
{
    struct labclk_data *data = dev->data;
    int rc = KW_OK;
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (id != 0)
        return KW_EINVAL;

    uint32_t key = kw_drv_spin_lock(&data->lock);
    if (!kw_dev_is_ready(dev))
        rc = KW_ENODEV;
    else if (on && data->users == 255)
        rc = KW_EBUSY;
    else if (!on && data->users == 0)
        rc = KW_EINVAL;
    else if (on)
        data->users++;
    else
        data->users--;
    kw_drv_spin_unlock(&data->lock, key);
    return rc;
}

static int enable(const struct kw_device *dev, uint32_t id)  { return gate(dev, id, 1); }
static int disable(const struct kw_device *dev, uint32_t id) { return gate(dev, id, 0); }

static uint32_t rate(const struct kw_device *dev, uint32_t id)
{
    const struct labclk_cfg *cfg = dev->cfg;
    return id == 0 && kw_dev_is_ready(dev) ? cfg->hz : 0;
}

const struct kw_clock_ops labclk_api = { .enable = enable, .disable = disable, .get_rate = rate };
const struct kw_driver kw_drv_labclk = { .probe = probe, .api = &labclk_api };
