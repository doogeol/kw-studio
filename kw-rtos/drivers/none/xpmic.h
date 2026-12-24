/* Driver xpmic: a device on an I2C bus with 256 registers of 8 bits, "kw,placeholder-pmic". THE DEVICE IS INVENTED: it is
 * the pattern for the driver of a chip on a bus, which knows its bus and its address from the devicetree and has no class
 * of its own. */
#ifndef DRV_XPMIC_H
#define DRV_XPMIC_H

#include <stdint.h>
#include <kw/device.h>

/* Reads register reg into *value. KW_OK; KW_ENODEV: the device or its bus is not ready, or the chip does not answer; else
 * as kw_i2c_transfer(). Thread or boot. */
int xpmic_reg_read(const struct kw_device *dev, uint8_t reg, uint8_t *value);
/* Writes value into register reg. Results and contexts as xpmic_reg_read(). */
int xpmic_reg_write(const struct kw_device *dev, uint8_t reg, uint8_t value);

#endif /* DRV_XPMIC_H */
