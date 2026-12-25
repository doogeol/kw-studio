/* kw-rom: device class "flash": a serial flash that is read byte by byte. Results: 0 = done, -1 = failed. */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H
#include <kw/device.h>

struct kw_flash_ops {
    int (*init)(const struct kw_device *dev);
    int (*read)(const struct kw_device *dev, uint32_t off, uint8_t *dst, uint32_t len);
};
/* Wake, reset, then up to 500 ms for "not busy"; -1 at once if the controller of the bus does not finish a byte. */
KW_INLINE int kw_flash_init(const struct kw_device *dev) { return KW_API(dev, struct kw_flash_ops)->init(dev); }
/* -1: the controller of the bus stopped, or, without any access, the range does not end before KW_ROM_NOR_CEIL. */
KW_INLINE int kw_flash_read(const struct kw_device *dev, uint32_t off, uint8_t *dst, uint32_t len)
{ return KW_API(dev, struct kw_flash_ops)->read(dev, off, dst, len); }
#endif
