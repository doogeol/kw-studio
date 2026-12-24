/* kw-rtos: what the storage classes (flash, block, mmc) have in common: the description of a storage device.
 *
 * There is no table of operations that all of them share. kw_flash_geometry(), kw_block_geometry() and kw_part_geometry()
 * fill in the structure below; the partition layer (kw/storage.h) branches on the class of the device and calls the
 * functions of that class. */
#ifndef KW_DRIVERS_STORAGE_H
#define KW_DRIVERS_STORAGE_H

#include <stdint.h>

/* Size and rules of a storage device, or of a partition on it. Constant while the device is ready. */
struct kw_storage_geometry {
    uint32_t unit;                  /* bytes in an addressable unit: 1 (flash), 512 (eMMC, RAM disk) */
    uint32_t count;                 /* number of units */
    uint32_t erase_units;           /* units in an erase block; 0: nothing needs erasing, a write replaces the data */
    uint32_t flags;                 /* KW_STORAGE_F_* */
};

/* kw_storage_geometry.flags: neither writing nor erasing is possible. */
#define KW_STORAGE_F_READ_ONLY 0x01u
/* kw_storage_geometry.flags: a write without an erase before it leaves old AND new (NOR flash). */
#define KW_STORAGE_F_AND_WRITE 0x02u

#endif /* KW_DRIVERS_STORAGE_H */
