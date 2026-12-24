/* kw-rom: device class "spi": an SPI controller with one chip select. */
#ifndef KW_DRIVERS_SPI_H
#define KW_DRIVERS_SPI_H
#include <kw/device.h>

struct kw_spi_ops {
    void     (*init)(const struct kw_device *dev);              /* mode 0, 8 bits, a clock the reset clock allows */
    void     (*cs)(const struct kw_device *dev, uint32_t on);   /* 1 = chip selected */
    uint32_t (*xfer)(const struct kw_device *dev, uint32_t tx);
};
KW_INLINE void kw_spi_init(const struct kw_device *dev) { KW_API(dev, struct kw_spi_ops)->init(dev); }
KW_INLINE void kw_spi_cs(const struct kw_device *dev, uint32_t on) { KW_API(dev, struct kw_spi_ops)->cs(dev, on); }
/* One byte out, one byte in: 0..255, or KW_SPI_TIMEOUT when the controller has not finished it after 10 ms. A controller
 * without a clock reads as 0: a driver must wait for a bit that turns 1. Its loop serves the watchdog. */
#define KW_SPI_TIMEOUT 0xFFFFFFFFu
KW_INLINE uint32_t kw_spi_xfer(const struct kw_device *dev, uint32_t tx) { return KW_API(dev, struct kw_spi_ops)->xfer(dev, tx); }
#endif
