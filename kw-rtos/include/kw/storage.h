/* kw-rtos partition layer: the fixed partitions of the devicetree behind one set of calls, whatever holds them: a NOR flash, an
 * eMMC or a RAM disk. Component storage, KW_CFG_STORAGE; it needs the driver model.
 *
 * A partition is a window onto its storage device. Unit 0 is the first unit of the window, and units are those of the device:
 * bytes on a NOR flash, blocks of 512 bytes on an eMMC and a RAM disk; kw_part_geometry() tells. A call checks the window and
 * the read-only mark of the partition, then it is the call of the class: kw_flash_*(), kw_block_*() or kw_emmc_*(). A partition
 * that does not lie inside its device, as the device itself tells its size, serves nothing: the others and the device do.
 *
 *     const struct kw_partition *p = &kw_partitions[KW_PART_CONFIG];      firmware: by the label, devicetree_generated.h
 *     const struct kw_partition *p = kw_part_find(7);                     anybody: by the number, kw,index; may be NULL
 *
 * Context of all kw_part_*() calls that take a partition: thread; on a NOR flash and a RAM disk also boot (before the
 * scheduler starts). The driver of a device with partitions is always built in, so nobody has to hold the device. */
#ifndef KW_STORAGE_H
#define KW_STORAGE_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/blockdev.h>
#include <kw/partition.h>
#include <kw/drivers/storage.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns the partition with this number, the property kw,index of the devicetree, or NULL. The number is the one that other
 * images know the partition by: 1 to 4 are the boot slots. Any context. */
const struct kw_partition *kw_part_find(uint32_t index);

/* The calls below take a partition that is not NULL. Results of all of them:
 *   KW_OK
 *   KW_EINVAL    [unit, unit + count) leaves the partition; the device was not touched. Or the partition is bad: it exceeds the
 *                size that the device reports, or on a NOR flash it does not begin and end at an erase block; or p is none of
 *                kw_partitions[]
 *   KW_ENODEV    the device is not ready. A call that has nothing to do asks it once only: kw_part_erase() on an eMMC and a RAM
 *                disk, kw_part_sync() on a NOR flash
 *   KW_EGUARD    a guard of the storage code has tripped, kw/guard.h: writes and erases are refused until the next reset
 *   other        an error of the class, unchanged
 * count 0 inside the partition is passed on: an eMMC and a RAM disk answer KW_OK, a NOR flash KW_EINVAL. */

/* Reads `count` units from unit number `unit` on into buf (any alignment). */
int kw_part_read(const struct kw_partition *p, uint32_t unit, void *buf, uint32_t count);
/* Writes `count` units from buf (any alignment). On a NOR flash nothing is erased: every bit ends as old AND new. Also
 * KW_EPERM: the partition or its device is read-only, or the partition is closed for writing, KW_PART_GUARDED: kw_guard_open() of
 * kw/guard.h; KW_EPROT: the flash is write-protected there. */
int kw_part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count);
/* Erases `count` units; on a NOR flash both numbers are multiples of its erase block, counted from the start of the DEVICE, and
 * the bytes read as 0xFF then. On an eMMC and a RAM disk there is nothing to erase: KW_OK, and the old data stay. Also
 * KW_EPERM and KW_EPROT as for kw_part_write(). */
int kw_part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count);
/* Everything that was written to the DEVICE of the partition is on the medium when this returns KW_OK. */
int kw_part_sync(const struct kw_partition *p);
/* Fills in *g: unit, erase_units and flags of the device, the number of units of the partition, and KW_STORAGE_F_READ_ONLY for
 * a read-only partition, too. */
int kw_part_geometry(const struct kw_partition *p, struct kw_storage_geometry *g);

/* Compares every partition with its device again. Nobody has to call it: the first call on a partition does that, and a good
 * answer is kept. It is for a start that wants to know at once, and for a device that may have become another one, behind
 * kw_emmc_restart(). KW_OK: all of them lie inside their devices; else the first error: KW_EINVAL for a bad partition, KW_ENODEV
 * for a device that is not ready, whose partitions are asked again later. As the calls above; not for modules. */
int kw_storage_attach(void);

/* A partition as a block device for kw_fs_mount() and kw_fs_format(): 44 bytes, supplied by the caller, valid as long as the
 * file system is mounted. */
struct kw_part_blockdev {
    kw_blockdev_t bd;                   /* hand &pb->bd to the file system */
    const struct kw_partition *part;    /* private */
    uint32_t block_units;               /* private: units of a file-system block */
};
/* Fills in *pb for partition p. block_bytes: size of a file-system block; 0: the erase block of the device, or 4096 on a device
 * that needs no erase. Then read_size = prog_size = unit of the device in bytes, block_size = block_bytes, and block_count =
 * the whole blocks of the partition. A file system needs a cache that is a multiple of read_size (KW_CFG_FS_CACHE=512 on an
 * eMMC or a RAM disk) and 4 blocks at least: kw_fs_mount() refuses anything else.
 *   KW_OK
 *   KW_EINVAL    the partition is bad, see above; block_bytes is no
 *                multiple of the unit and of the erase block; or not one block fits
 *   KW_ENODEV    the device is not ready
 *   other        an error of the class
 * The functions of pb->bd return 0 or a negative code. Nothing is read or written here. */
int kw_blockdev_from_partition(const struct kw_partition *p, struct kw_part_blockdev *pb, uint32_t block_bytes);

/* Before a reset or a power-off that the firmware asks for: everything that was written to a storage device is on the medium
 * when it returns, and an eMMC is quiesced: from then on its calls answer KW_ENODEV until the reset or kw_emmc_restart(). For
 * all storage devices, with or without partitions; a NOR flash needs nothing, because a write has returned only when the chip
 * was ready. A device that is not ready is skipped, one that fails does not keep the others from their turn.
 * KW_OK, or the first error; KW_OK and no code at all without KW_CFG_STORAGE or without the driver model, so that a caller
 * needs no #if. Thread. Not for modules. */
#if KW_CFG_STORAGE && KW_CFG_DRIVER_MODEL
int kw_storage_sync_all(void);
#else
static inline int kw_storage_sync_all(void) { return KW_OK; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_STORAGE_H */
