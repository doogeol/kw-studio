/* kw-bl1, class flash: a NOR flash that is read by address. Results: 0 = done, -1 = failed. */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H
#include <kw/device.h>

struct kw_flash_ops {
    int  (*init)(const struct kw_device *dev);                          /* with its bus: wake, reset, up to 500 ms for "not busy" */
    int  (*read)(const struct kw_device *dev, uint32_t off, uint8_t *dst, uint32_t len);
    /* Inside one 256-byte page; bits only clear. Waits up to 20 ms for the end; the caller reads back. */
    int  (*program)(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len);
};

KW_INLINE int kw_flash_init(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_flash_ops)->init(dev);
}

KW_INLINE int kw_flash_read(const struct kw_device *dev, uint32_t off, uint8_t *dst, uint32_t len)
{
    return KW_API(dev, struct kw_flash_ops)->read(dev, off, dst, len);
}

KW_INLINE int kw_flash_program(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len)
{
    return KW_API(dev, struct kw_flash_ops)->program(dev, off, src, len);
}
#endif
