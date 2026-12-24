/* kw-bl1, class spi: a SPI controller as master, mode 0, one byte at a time, one chip select. */
#ifndef KW_DRIVERS_SPI_H
#define KW_DRIVERS_SPI_H
#include <kw/device.h>

#define KW_SPI_TIMEOUT 0xFFFFFFFFu       /* no byte came within 10 ms */

struct kw_spi_ops {
    void     (*init)(const struct kw_device *dev);
    void     (*cs)(const struct kw_device *dev, uint32_t on);           /* 1 = selects the device on the bus */
    uint32_t (*xfer)(const struct kw_device *dev, uint32_t tx);         /* sends the low byte, returns the byte received or KW_SPI_TIMEOUT */
};

KW_INLINE void kw_spi_init(const struct kw_device *dev)
{
    KW_API(dev, struct kw_spi_ops)->init(dev);
}

KW_INLINE void kw_spi_cs(const struct kw_device *dev, uint32_t on)
{
    KW_API(dev, struct kw_spi_ops)->cs(dev, on);
}

KW_INLINE uint32_t kw_spi_xfer(const struct kw_device *dev, uint32_t tx)
{
    return KW_API(dev, struct kw_spi_ops)->xfer(dev, tx);
}
#endif
