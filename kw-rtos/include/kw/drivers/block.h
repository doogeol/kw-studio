/* Class "block" (KW_CLASS_BLOCK): a memory of equal blocks that a write replaces, without an erase before it. The RAM disk
 * of drivers/block/ramdev.c is one. An eMMC is not: it has a class of its own (kw/emmc.h).
 *
 * Every call below is one jump to the driver of the device, which checks the arguments and the state of the device. Block
 * numbers and counts are in blocks of the size that kw_block_geometry() tells.
 *
 * Context of all calls: thread, or boot (before the scheduler starts). KW_ENODEV: the device is not ready. A device that a
 * loadable driver may serve is held with kw_dev_get() while it is used. */
#ifndef KW_DRIVERS_BLOCK_H
#define KW_DRIVERS_BLOCK_H

#include <kw/device.h>
#include <kw/linker.h>
#include <kw/drivers/storage.h>

/* Operations of a block driver. The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are
 * appended; none is ever removed, moved or made to depend on an option. Contracts: the functions of the same names below.
 * All: thread or boot. */
struct kw_block_ops {
    int (*read)(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count);
    int (*write)(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count);
    int (*geometry)(const struct kw_device *dev, struct kw_storage_geometry *g);
    int (*sync)(const struct kw_device *dev);       /* optional. NULL: what write() has taken is safe when it returns */
};

/* Reads `count` blocks from block number `block` on into buf (any alignment). KW_OK, also for count 0; KW_EINVAL: beyond the
 * end of the device, buf NULL, or buf inside the running firmware (kw_guard_dest()); else an error of the driver. */
KW_THIN int kw_block_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count);
/* Replaces `count` blocks from block number `block` on by the bytes at buf (any alignment). Results as kw_block_read();
 * KW_EPERM: a read-only device, or a partition that is closed for writing (kw/guard.h); KW_EGUARD: a guard has tripped. The data are safe after kw_block_sync(). */
KW_THIN int kw_block_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count);
/* Tells the size: unit = bytes of a block, count = number of blocks, erase_units 0; flags KW_STORAGE_F_READ_ONLY on a device
 * that refuses writes. KW_OK. */
KW_THIN int kw_block_geometry(const struct kw_device *dev, struct kw_storage_geometry *g);
/* Brings on the medium what earlier writes have left in a buffer of the device. KW_OK, also for a driver that has no such
 * buffer, whatever the state of its device; else an error of the driver. */
KW_THIN int kw_block_sync(const struct kw_device *dev);

#ifndef KW_MODULE_BUILD
/* Built-in code: one jump through the table of the device. */
KW_THIN int kw_block_read(const struct kw_device *dev, uint32_t block, void *buf, uint32_t count)
{
    return KW_API(dev, struct kw_block_ops)->read(dev, block, buf, count);
}
KW_THIN int kw_block_write(const struct kw_device *dev, uint32_t block, const void *buf, uint32_t count)
{
    return KW_API(dev, struct kw_block_ops)->write(dev, block, buf, count);
}
KW_THIN int kw_block_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    return KW_API(dev, struct kw_block_ops)->geometry(dev, g);
}
KW_THIN int kw_block_sync(const struct kw_device *dev)
{
    const struct kw_block_ops *ops = KW_API(dev, struct kw_block_ops);

    return ops->sync != NULL ? ops->sync(dev) : KW_OK;
}
#endif

#if KW_CFG_DRIVER_MODULES
/* What a loadable block driver calls instead of kw_driver_register(): same arguments, results and context. */
int kw_block_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_DRIVERS_BLOCK_H */
