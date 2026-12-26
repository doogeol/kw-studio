/* For a test of a host controller: the operations of its table with commands and bus conditions of the test's own. They go through the
 * door of the class (drivers/mmc/mmc_owner.h), which lets every command pass here (kw_mmc_door_plain), and take the lock of the
 * host for the time of the call unless the caller holds it. What the door refuses is tested in test_mmc_door.c. */
#ifndef MMC_DOOR_H
#define MMC_DOOR_H

#include "devicetree_generated.h"
#include <kw/drivers/mmc.h>
#include "mmc/mmc_owner.h"
#include "mmc_life.h"

/* 1: the lock was taken here; 0: the caller has it; or the error. A device that the test has made at run time gets the spare row. */
static inline int door_enter(const struct kw_device *dev)
{
    const struct kw_mmc_host *h = dev->data;
    uint32_t i, known = 0;
    int r;

    for (i = 0; i < KW_DT_MMC_HOSTS; i++)
        known |= kw_mmc_hosts[i] == dev;
    if (known == 0u)
        kw_mmc_test_host = dev;
    if (h->lock.nest != 0u && h->lock.owner == kw_thread_self())
        return 0;
    r = kw_mmc_host_lock(dev);
    return r == KW_OK ? 1 : r;
}

static inline int door_leave(const struct kw_device *dev, int mine, int r)
{
    if (mine == 1)
        kw_mmc_host_unlock(dev);
    return r;
}

static inline int door_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    int mine = door_enter(dev);

    kw_mmc_door_plain = 1;
    return mine < 0 ? mine : door_leave(dev, mine, kw_mmc_owner_request(dev, req));
}

static inline int door_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    int mine = door_enter(dev);

    return mine < 0 ? mine : door_leave(dev, mine, kw_mmc_owner_set_ios(dev, ios));
}

static inline int door_hw_reset(const struct kw_device *dev)
{
    int mine = door_enter(dev);

    return mine < 0 ? mine : door_leave(dev, mine, kw_mmc_owner_hw_reset(dev));
}

static inline int door_busy(const struct kw_device *dev) { return kw_mmc_owner_busy(dev); }

#endif /* MMC_DOOR_H */
