/* Driver ramdev: a RAM disk behind class "block". Its size is KW_CFG_RAMDISK_BYTES; every "kw,ramdisk" node has memory of its
 * own.
 *
 * No lock: a call copies and is done, and it changes nothing but the blocks it names. Calls on the same blocks at the same
 * time, one of them a write, leave or read a mixture; a file system above serialises its own. */
#include <string.h>
#include <kw/drivers/block.h>
#include "block/ramdev.h"
#include <kw/guard.h>
#include <kw/dtcfg/ramdev.h>

#define BLOCKS ((uint32_t)KW_CFG_RAMDISK_BYTES / RAMDEV_BLOCK)

static int ramdev_check(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    return buf == NULL || block > BLOCKS || count > BLOCKS - block ? KW_EINVAL : KW_OK;     /* the sum could wrap around */
}

static int ramdev_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count)
{
    const struct ramdev_data *d = dev->data;
    int r = ramdev_check(dev, block, buf, count);

    if (r == KW_OK && !KW_GUARD_CHECK(MEM_M1, kw_guard_dest(buf, count * RAMDEV_BLOCK)))
        return KW_EINVAL;
    if (r == KW_OK)
        memcpy(buf, d->mem + block * RAMDEV_BLOCK, count * RAMDEV_BLOCK);
    return r;
}

static int ramdev_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    struct ramdev_data *d = dev->data;
    int r = ramdev_check(dev, block, buf, count);

    if (r == KW_OK)
        memcpy(d->mem + block * RAMDEV_BLOCK, buf, count * RAMDEV_BLOCK);
    return r;
}

static int ramdev_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    *g = (struct kw_storage_geometry){ .unit = RAMDEV_BLOCK, .count = BLOCKS };
    return KW_OK;
}

const struct kw_block_ops ramdev_api = {
    .read = ramdev_read, .write = ramdev_write, .geometry = ramdev_geometry,
};

static int ramdev_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_OK;
}

const struct kw_driver kw_drv_ramdev = { .probe = ramdev_probe, .api = &ramdev_api };
