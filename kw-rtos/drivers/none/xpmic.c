/* Driver xpmic: registers of a chip on an I2C bus. THE DEVICE IS INVENTED, see xpmic.h.
 *
 * It keeps no state and takes no lock: the class locks the bus for each transfer, and one transfer is one access. */
#include "none/xpmic.h"
#include <kw/drivers/i2c.h>
#include <kw/dtcfg/xpmic.h>

#define XPMIC_ID    0x00u           /* any value; it is read to see whether the chip answers */

static int xpmic_read(const struct kw_device *dev, uint8_t reg, uint8_t *value)
{
    const struct xpmic_cfg *cfg = dev->cfg;

    return kw_i2c_write_read(cfg->bus, cfg->addr, &reg, 1u, value, 1u);
}

int xpmic_reg_read(const struct kw_device *dev, uint8_t reg, uint8_t *value)
{
    return kw_dev_is_ready(dev) ? xpmic_read(dev, reg, value) : KW_ENODEV;
}

int xpmic_reg_write(const struct kw_device *dev, uint8_t reg, uint8_t value)
{
    const struct xpmic_cfg *cfg = dev->cfg;
    uint8_t out[2] = { reg, value };

    return kw_dev_is_ready(dev) ? kw_i2c_write(cfg->bus, cfg->addr, out, sizeof out) : KW_ENODEV;
}

/* The bus was probed before: it is a provider of this device. An address that nobody acknowledges is KW_ENODEV, which the
 * driver core takes for "not fitted", no failure. */
static int xpmic_probe(const struct kw_device *dev)
{
    uint8_t id;

    return xpmic_read(dev, XPMIC_ID, &id);
}

const struct kw_driver kw_drv_xpmic = {
    .probe = xpmic_probe,
};
