/* kw-rtos partition layer.
 *
 * Every call finds the class of the device in kw_storage_class[] and calls the function of that class: one branch, no table of
 * its own. A branch exists only for a class that the image has, so an image without an eMMC refers to none of its functions.
 * There is no lock and no state here: the classes have theirs. */
#include <kw/storage.h>

#if KW_CFG_DRIVER_MODEL
#include <devicetree_generated.h>
#include <kw/kw_export.h>
#if KW_DT_CLASS_FLASH > 0
#include <kw/drivers/flash.h>
#endif
#if KW_DT_CLASS_BLOCK > 0
#include <kw/drivers/block.h>
#endif
#if KW_DT_CLASS_MMC > 0
#include <kw/emmc.h>
#endif

#if KW_DT_NUM_PARTITIONS > 0
const struct kw_partition *kw_part_find(uint32_t index)
{
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_PARTITIONS; i++) {
        if (kw_partitions[i].index == index)
            return &kw_partitions[i];
    }
    return NULL;
}

/* [unit, unit + count) lies in the partition. The sum could wrap around. */
static int inside(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    return unit <= p->count && count <= p->count - unit;
}

int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    const struct kw_device *dev = kw_storage[p->storage];

    if (!inside(p, unit, count))
        return KW_EINVAL;
    unit += p->start;
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_read(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_read(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_read(dev, p->hw_part, unit, buf, count);
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count)
{
    const struct kw_device *dev = kw_storage[p->storage];

    if (p->flags & KW_PART_RO)
        return KW_EPERM;
    if (!inside(p, unit, count))
        return KW_EINVAL;
    unit += p->start;
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_write(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_write(dev, unit, buf, count);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_write(dev, p->hw_part, unit, buf, count);   /* one block: a reliable write, see there */
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    if (p->flags & KW_PART_RO)
        return KW_EPERM;
    if (!inside(p, unit, count))
        return KW_EINVAL;
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_erase(kw_storage[p->storage], p->start + unit, count);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return KW_OK;
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return KW_OK;
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_sync(const struct kw_partition *p)
{
    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return KW_OK;              /* a write returns when the chip is ready */
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_sync(kw_storage[p->storage]);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC:   return kw_emmc_sync(kw_storage[p->storage]);
#endif
    default:             return KW_ENOTSUP;
    }
}

/* Of the whole device, or of the area of the eMMC that holds the partition. */
static int device_geometry(const struct kw_partition *p, struct kw_storage_geometry *g)
{
    const struct kw_device *dev = kw_storage[p->storage];

    switch (kw_storage_class[p->storage]) {
#if KW_DT_CLASS_FLASH > 0
    case KW_CLASS_FLASH: return kw_flash_geometry(dev, g);
#endif
#if KW_DT_CLASS_BLOCK > 0
    case KW_CLASS_BLOCK: return kw_block_geometry(dev, g);
#endif
#if KW_DT_CLASS_MMC > 0
    case KW_CLASS_MMC: {
        struct kw_emmc_info info;
        int r = kw_emmc_get_info(dev, &info);

        if (r != KW_OK)
            return r;
        g->unit = 512u;
        g->count = p->hw_part == KW_EMMC_AREA_USER ? info.sec_count : info.boot_blocks;
        g->erase_units = 0u;
        g->flags = 0u;
        return g->count != 0u ? KW_OK : KW_EINVAL;
    }
#endif
    default:             return KW_ENOTSUP;
    }
}

int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g)
{
    int r = device_geometry(p, g);

    if (r == KW_OK) {
        g->count = p->count;
        if (p->flags & KW_PART_RO)
            g->flags |= KW_STORAGE_F_READ_ONLY;
    }
    return r;
}

/* ---- a partition as a block device: offsets and sizes are multiples of read_size, which is one unit ---- */
/* 1: the block does not exist, or the piece leaves it or is not made of whole units. The number of the first unit could go round
 * in 32 bits and pass the test of the partition as another block. */
static int pb_bad(const struct kw_part_blockdev *pb, uint32_t block, uint32_t off, uint32_t size)
{
    uint32_t unit = pb->bd.read_size;

    return block >= pb->bd.block_count || off > pb->bd.block_size || size > pb->bd.block_size - off ||
           off % unit != 0u || size % unit != 0u;
}

static int pb_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    const struct kw_part_blockdev *pb = ctx;
    uint32_t unit = pb->bd.read_size;

    if (pb_bad(pb, block, off, size))
        return KW_EINVAL;
    return kw_part_read(pb->part, block * pb->block_units + off / unit, buf, size / unit);
}

static int pb_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    const struct kw_part_blockdev *pb = ctx;
    uint32_t unit = pb->bd.read_size;

    if (pb_bad(pb, block, off, size))
        return KW_EINVAL;
    return kw_part_write(pb->part, block * pb->block_units + off / unit, buf, size / unit);
}

static int pb_erase(void *ctx, uint32_t block)
{
    const struct kw_part_blockdev *pb = ctx;

    if (pb_bad(pb, block, 0u, 0u))
        return KW_EINVAL;
    return kw_part_erase(pb->part, block * pb->block_units, pb->block_units);
}

static int pb_sync(void *ctx)
{
    const struct kw_part_blockdev *pb = ctx;

    return kw_part_sync(pb->part);
}

int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes)
{
    struct kw_storage_geometry g;
    uint32_t units, erase;
    int r = device_geometry(p, &g);

    if (r != KW_OK)
        return r;
    if (p->start > g.count || p->count > g.count - p->start)    /* the devicetree need not know the size of the chip */
        return KW_EINVAL;
    erase = g.erase_units != 0u ? g.erase_units : 1u;
    if (block_bytes == 0u)
        block_bytes = g.erase_units != 0u ? g.erase_units * g.unit : 4096u;
    units = block_bytes / g.unit;
    if (block_bytes % g.unit != 0u || units % erase != 0u || p->start % erase != 0u || p->count < units)
        return KW_EINVAL;
    pb->part = p;
    pb->block_units = units;
    pb->bd = (kw_blockdev_t){
        .read = pb_read, .prog = pb_prog, .erase = pb_erase, .sync = pb_sync, .ctx = pb,
        .read_size = g.unit, .prog_size = g.unit, .block_size = block_bytes, .block_count = p->count / units,
    };
    return KW_OK;
}

#else   /* No partitions, so nobody can have one to pass. The functions exist because their export lines name them. */
const struct kw_partition *kw_part_find(uint32_t index) { (void)index; return NULL; }
int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count)
{
    (void)p; (void)unit; (void)buf; (void)count;
    return KW_EINVAL;
}
int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count)
{
    (void)p; (void)unit; (void)buf; (void)count;
    return KW_EINVAL;
}
int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count)
{
    (void)p; (void)unit; (void)count;
    return KW_EINVAL;
}
int kw_part_sync(const struct kw_partition *p) { (void)p; return KW_EINVAL; }
int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g) { (void)p; (void)g; return KW_EINVAL; }
int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes)
{
    (void)p; (void)pb; (void)block_bytes;
    return KW_EINVAL;
}
#endif

/* Walks the devices, not kw_storage[], which has those with partitions only. */
int kw_storage_sync_all(void)
{
    int first = KW_OK;
#if KW_DT_CLASS_BLOCK > 0 || KW_DT_CLASS_MMC > 0
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        int r;

        switch (kw_dev_class[i]) {
#if KW_DT_CLASS_BLOCK > 0
        case KW_CLASS_BLOCK:
            r = kw_dev_get(dev);                    /* only a ready device; a loadable driver stays during the call */
            if (r == KW_OK) {
                r = kw_block_sync(dev);
                kw_dev_put(dev);
            }
            break;
#endif
#if KW_DT_CLASS_MMC > 0
        case KW_CLASS_MMC:
            r = kw_emmc_quiesce(dev);               /* asks for the state itself */
            break;
#endif
        default:
            continue;
        }
        if (r != KW_OK && r != KW_ENODEV && first == KW_OK)
            first = r;
    }
#endif
    return first;
}

KW_EXPORT_HEADER(storage, "kw/storage.h");
KW_EXPORT_RULE(storage, "const " KW_EXPORT_CODES);
KW_EXPORT(storage, kw_part_find);
KW_EXPORT(storage, kw_part_read);
KW_EXPORT(storage, kw_part_write);
KW_EXPORT(storage, kw_part_erase);
KW_EXPORT(storage, kw_part_sync);
KW_EXPORT(storage, kw_part_geometry);
KW_EXPORT(storage, kw_blockdev_from_partition);
#endif /* KW_CFG_DRIVER_MODEL */
