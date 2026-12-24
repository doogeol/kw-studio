/* Clock controller of the bus tests: counters instead of gates. */
#include "simclk.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/simclk.h>

int simclk_on[4], simclk_fail;

static int simclk_enable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    if (simclk_fail == KW_OK)
        simclk_on[id % 4u]++;
    return simclk_fail;
}

static int simclk_disable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    simclk_on[id % 4u]--;
    return KW_OK;
}

static uint32_t simclk_get_rate(const struct kw_device *dev, uint32_t id)
{
    (void)id;
    return ((const struct simclk_cfg *)dev->cfg)->rate;
}

static int simclk_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_OK;
}

const struct kw_clock_ops simclk_api = {
    .enable = simclk_enable, .disable = simclk_disable, .get_rate = simclk_get_rate,
};

const struct kw_driver kw_drv_simclk = {
    .probe = simclk_probe, .api = &simclk_api,
};
