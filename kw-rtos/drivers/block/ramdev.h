/* Driver ramdev ("kw,ramdisk"): a RAM disk as a device of class "block". */
#ifndef DRV_RAMDEV_H
#define DRV_RAMDEV_H

#include <stdint.h>
#include <kw/kw_config.h>

#define RAMDEV_BLOCK 512u                   /* bytes of a block: that of an eMMC, so code can be tried without one */

/* The memory of one device: zero at reset, and nothing of it is kept over a reset. Aligned for a fast memcpy(). */
struct ramdev_data {
    _Alignas(4) uint8_t mem[KW_CFG_RAMDISK_BYTES];
};

#endif /* DRV_RAMDEV_H */
