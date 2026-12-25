/* kw-rtos: fixed partitions of storage devices, generated from the "fixed-partitions" nodes of the devicetree. */
#ifndef KW_PARTITION_H
#define KW_PARTITION_H

#include <stdint.h>

/* One partition, an element of the generated table kw_partitions[]: 12 bytes. */
struct kw_partition {
    uint32_t start;         /* first unit: bytes on NOR flash, 512-byte blocks on eMMC */
    uint32_t count;         /* number of units */
    uint8_t  storage;       /* enum kw_dt_storage: index into kw_storage[] */
    uint8_t  hw_part;       /* eMMC: 0 user area, 1 boot area 1, 2 boot area 2. Others: 0 */
    uint8_t  flags;         /* KW_PART_* */
    uint8_t  index;         /* kw,index of the devicetree: the number by which other images know the partition */
};
/* Bits of kw_partition.flags. */
#define KW_PART_RO      0x01u   /* "read-only" in the devicetree: writes and erases are refused */
#define KW_PART_GUARDED 0x02u   /* closed for writing until kw_guard_open(), kw/guard.h: a boot slot (index 1 to 4), or "kw,guarded"
                                 * or "read-only" in the devicetree; the last one cannot be opened */

/* One area that is closed for writing, an element of the generated table kw_guards[]: 12 bytes. Its index is KW_GUARD_ID_<LABEL>
 * for a partition and KW_GUARD_ID_<HOST>_BOOT1 and _BOOT2 for the boot areas of an eMMC. The rows of the partitions come first. */
struct kw_guard_area {
    uint32_t start, count;  /* units of the device */
    uint8_t  dev;           /* index into kw_devices[] */
    uint8_t  area;          /* as kw_partition.hw_part */
    uint8_t  flags;         /* KW_GUARD_F_* */
    uint8_t  slot;          /* 1 to 4: this boot slot; 0: none */
};
#define KW_GUARD_F_RO       0x01u   /* cannot be opened */
#define KW_GUARD_F_WHOLE    0x02u   /* a boot area from its first to its last block */

#endif /* KW_PARTITION_H */
