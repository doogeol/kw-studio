#include <string.h>
#include <kw/drivers/block.h>
#include <kw/dtcfg/tblk.h>
#include "tblk.h"

static int tblk_check(const struct kw_device *dev, uint32_t block, uint32_t count)
{
    struct tblk_data *d = dev->data;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    d->block = block;
    d->count = count;
    return block > TBLK_BLOCKS || count > TBLK_BLOCKS - block ? KW_EINVAL : KW_OK;
}
static int tblk_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count)
{
    int r = tblk_check(dev, block, count);
    uint32_t i;

    ((struct tblk_data *)dev->data)->reads++;
    for (i = 0; r == KW_OK && i < count; i++)
        memset((uint8_t *)buf + i * 512u, (int)(block + i), 512u);
    return r;
}
static int tblk_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    (void)buf;
    ((struct tblk_data *)dev->data)->writes++;
    return tblk_check(dev, block, count);
}
static int tblk_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    *g = (struct kw_storage_geometry){ .unit = 512u, .count = TBLK_BLOCKS };
    return KW_OK;
}
static int tblk_sync(const struct kw_device *dev)
{
    struct tblk_data *d = dev->data;

    d->syncs++;
    return d->sync_result;
}
const struct kw_block_ops tblk_api = { .read = tblk_read, .write = tblk_write, .geometry = tblk_geometry, .sync = tblk_sync };

static int tblk_probe(const struct kw_device *dev) { return ((struct tblk_data *)dev->data)->probe_result; }
static void tblk_remove(const struct kw_device *dev) { (void)dev; }
const struct kw_driver kw_drv_tblk = { .probe = tblk_probe, .remove = tblk_remove, .api = &tblk_api };
