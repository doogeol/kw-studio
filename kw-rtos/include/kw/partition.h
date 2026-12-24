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
#define KW_PART_RO 0x01u    /* "read-only" in the devicetree: writes and erases are refused */

#endif /* KW_PARTITION_H */
