/* kw-rtos: eMMC devices, the calls of the eMMC subsystem (subsys/emmc, option KW_CFG_EMMC).
 *
 * `dev` is always the HOST device: KW_DT_ALIAS_MMC0, &kw_dev_<label>, KW_DT_PART_<X>_DEVICE; in a module
 * kw_dev_find("mmc0"). Block numbers and counts are in units of 512 bytes.
 *
 * Firmware code normally goes through the partition layer, kw_part_*() of kw/storage.h, whose branch for class mmc calls the
 * functions below directly: area = hw_part of the partition, unit 512, nothing needs erasing. Writes into a read-only partition
 * are refused there; kw_emmc_write() reaches the whole device.
 *
 * A range that leaves its area never reaches the device. Three checks see to that which share nothing (kw/guard.h): at the entry of
 * every call; directly before the command, in the area that is selected then and with a limit that was read a second time; and once
 * more as the command leaves, about what stands on the wire (drivers/mmc/mmc_owner.h).
 *
 * These functions are the only way to the device: a program, a module or another part of the firmware cannot send it a command of its
 * own, for whatever purpose (kw/drivers/mmc.h). What is asked most often without a transfer: kw_emmc_get_status(),
 * kw_emmc_get_ext_csd(), kw_emmc_get_info(). */
#ifndef KW_EMMC_H
#define KW_EMMC_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/storage.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Areas of a device, each with block numbers of its own from 0. The values of kw_partition.hw_part. */
#define KW_EMMC_AREA_USER  0u           /* the user area */
#define KW_EMMC_AREA_BOOT1 1u           /* boot area 1 */
#define KW_EMMC_AREA_BOOT2 2u           /* boot area 2 */

/* ---- transfers -------------------------------------------------------------------------------------- */
/* Common results of all calls below: KW_EINVAL: area above 2, a boot area the device lacks,
 * [block, block + count) outside the area, NULL buffer, a buffer that would leave the address space, a read into
 * the running firmware (kw_guard_dest()), or the device refuses the address; KW_ENODEV:
 * the host device is not ready, or the card was quiesced; KW_EISR: the caller may not block (nothing
 * was sent); KW_EIO / KW_ETIMEOUT: the device or the bus failed after all retries and one
 * re-initialisation (KW_EIO also for a block that the device cannot read, which it shows by sending nothing), in which a disturbed command is forgiven once (the card is then "stale" or
 * "failed"), also when the device has died: never KW_ENODEV for that; KW_EPERM: the device reports
 * write protection, or a write or erase meets a boot slot, a boot area or another area that is closed for writing
 * (kw_guard_open(), kw/guard.h; nothing was written); KW_EGUARD: a check before a command had to stop this request, or one before it: then no storage
 * is written until the next reset, and reads go on (kw/guard.h). A device that refuses an address inside the size it has stated is
 * recorded there, too (KW_GUARD_SITE_EMMC_CARD), with the same consequence. count 0 returns KW_OK after the checks.
 * All: thread; never a handler, never before the scheduler runs. Stack: 510 bytes, 640 when
 * the call ends in a re-initialisation. A call may take seconds (busy times) and sleeps in between.
 * Calls of several threads are serialised. */

/* Reads count blocks of 512 bytes, starting at block of the area, into buf (any alignment). */
int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count);
/* Writes count blocks from buf (any alignment). Returns when the device has finished programming and reports no error: with
 * the cache off (default) the data is then on the medium. An interrupted write (power cut) may leave
 * the addressed blocks undefined. With KW_CFG_EMMC_RELIABLE a write of ONE block is sent as a reliable
 * write where the device has EN_REL_WR, whoever calls (kw_part_write() included), and as a plain write
 * where it has not. */
int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count);
#if KW_CFG_EMMC_RELIABLE
/* As kw_emmc_write(), with the reliable-write request: after a power cut every block holds either
 * its old or its new content, and the cache is bypassed. KW_ENOTSUP: the device lacks EN_REL_WR.
 * For writes of several blocks, and for a caller that must know: a single block written with
 * kw_emmc_write() is reliable already where the device can. */
int kw_emmc_write_reliable(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf,
                           uint32_t count);
#endif
/* Everything written is on the medium: flushes the cache when KW_CFG_EMMC_CACHE turned it on and
 * something was written since the last flush (limit 30 s), else nothing to do. KW_OK; with the cache
 * option also the error of the flush, and KW_EIO once when a re-initialisation of the device has
 * dropped data that an earlier kw_emmc_write() had acknowledged; what was written after that loss has
 * been flushed nevertheless. The device names no block with an error of the flush and tells of it once:
 * everything written since the last KW_OK may be lost then, and a later KW_OK speaks only for what is
 * written behind the error. */
int kw_emmc_sync(const struct kw_device *dev);
/* Values of the argument mode of kw_emmc_erase(). */
#define KW_EMMC_ERASE_TRIM    1u        /* the range then reads as ERASED_MEM_CONT (0x00 or 0xFF) */
#define KW_EMMC_ERASE_DISCARD 3u        /* the range may read old data or erased data */
#if KW_CFG_EMMC_ERASE
/* Tells the device that count blocks from block on hold no data; mode: KW_EMMC_ERASE_*. The range goes out in pieces of 512 KiB.
 * An error ends the call at once, nothing is repeated, and the front of the range may be erased then. KW_OK; the common results,
 * KW_EPERM also when only some of the blocks are write-protected, KW_EINVAL also for another mode; KW_ENOTSUP: the device lacks
 * the mode. Thread. */
int kw_emmc_erase(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t mode);
#endif

/* ---- facts and state -------------------------------------------------------------------------------- */
/* What kw_emmc_get_info() tells about the attached device: 36 bytes, no padding. */
struct kw_emmc_info {
    uint32_t cid[4];                    /* CID register, cid[3] = bits 127:96; cid[0] bits 7:0 = 0 */
    uint32_t sec_count;                 /* blocks of the user area */
    uint32_t boot_blocks;               /* blocks of each boot area, 0 = none */
    uint32_t clock_hz;                  /* card clock in force */
    uint8_t  ext_csd_rev;               /* EXT_CSD_REV: 5 = 4.41, 6 = 4.5, 7 = 5.0, 8 = 5.1 */
    uint8_t  bus_width;                 /* 1, 4, 8 */
    uint8_t  timing;                    /* KW_MMC_TIMING_* */
    uint8_t  flags;                     /* KW_EMMC_F_* */
    uint8_t  size_doubt;                /* 1: the two registers that state the capacity, SEC_COUNT of EXT_CSD and C_SIZE of
                                         * the CSD, do not fit together. The device is in use all the same, a byte-addressed
                                         * one with the smaller of the two sizes. Worth a line in the log of the board */
    uint8_t  reserved[3];               /* 0 */
};
/* Copies the facts of the attached device to info; no command is sent unless it has to be initialised again first. KW_OK; the
 * common results. Thread. */
int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info);
/* Reads the EXT_CSD register of the device (CMD8) into buf: 512 bytes at any alignment, byte n = index n. KW_OK; KW_EINVAL:
 * buf is NULL or lies in the running firmware; the common results. Thread. */
int kw_emmc_get_ext_csd(const struct kw_device *dev, void *buf);
/* Asks the device for its status (CMD13): *status = the 32 bits of the response R1. KW_OK; the common results. Thread. */
int kw_emmc_get_status(const struct kw_device *dev, uint32_t *status);

/* ---- reset and power-off of the board ---------------------------------------------------------------- */
/* Before a requested reset or power-off: flushes the cache, sends the power-off notification (option)
 * as the last command, leaves the device idle in transfer state with the user area selected, and
 * refuses every later call with KW_ENODEV. The controller keeps running. KW_OK; KW_ENODEV: the host is
 * not ready (nothing to do); KW_EISR; the error of the flush (the card is quiet nevertheless). A card
 * that is "stale" or "failed" is not parked (no command is sent): KW_OK, or with the cache option
 * KW_EIO when acknowledged data may be lost. Thread. */
int kw_emmc_quiesce(const struct kw_device *dev);
/* Undoes kw_emmc_quiesce(), or forces a re-initialisation from CMD0 (also of a "failed" card). KW_OK;
 * KW_ENODEV: the host is not ready or no card was ever attached; KW_EISR; KW_EIO / KW_ETIMEOUT: the
 * device did not come back. Thread. */
int kw_emmc_restart(const struct kw_device *dev);

#ifdef __cplusplus
}
#endif
#endif /* KW_EMMC_H */
