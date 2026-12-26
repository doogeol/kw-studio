/* A function of the life cycle of an eMMC host called by a test, in the state in which the driver core calls it (drivers/core/
 * kw_device.c). In every other one it is refused: kw_mmc_life() in drivers/mmc/mmc_owner.h. The state is afterwards what it was. */
#ifndef MMC_LIFE_H
#define MMC_LIFE_H

#include <kw/device.h>

/* fn: probe, resume, or kw_emmc_attach. */
static inline int life_start(const struct kw_device *dev, int (*fn)(const struct kw_device *dev))
{
    const uint8_t was = dev->state->state;
    int r;

    dev->state->state = KW_DEV_STARTING;
    r = fn(dev);
    dev->state->state = was;
    return r;
}

static inline void life_remove(const struct kw_device *dev)
{
    const uint8_t was = dev->state->state;

    dev->state->state = KW_DEV_STOPPING;
    dev->drv->remove(dev);
    dev->state->state = was;
}

#endif /* MMC_LIFE_H */
