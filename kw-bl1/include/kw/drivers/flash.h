/* kw-bl1, class flash: a NOR flash that is read by address. Results: 0 = done, -1 = failed. */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H
#include <kw/device.h>

struct kw_flash_ops {
    int  (*init)(const struct kw_device *dev);                          /* with its bus: wake, reset, up to 500 ms for "not busy" */
    /* Block blk (512 bytes) of the slot that begins at block first. -1 without any access: it does not end before KW_BL1_NOR_CEIL. */
    int  (*read)(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst);
    /* A tried word in the state record of slot 3 or 4, else -1 without any access; bits only clear. Waits up to 20 ms for the
     * end; the caller reads back. */
    int  (*program)(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len);
};

KW_INLINE int kw_flash_init(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_flash_ops)->init(dev);
}

KW_INLINE int kw_flash_read(const struct kw_device *dev, uint32_t first, uint32_t blk, uint8_t *dst)
{
    return KW_API(dev, struct kw_flash_ops)->read(dev, first, blk, dst);
}

KW_INLINE int kw_flash_program(const struct kw_device *dev, uint32_t off, const uint8_t *src, uint32_t len)
{
    return KW_API(dev, struct kw_flash_ops)->program(dev, off, src, len);
}
#endif
