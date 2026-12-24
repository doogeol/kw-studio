/* TEMPORARY stand-in for driver xpmic (placeholder device on an I2C bus): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/xpmic.h>

static int xpmic_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

const struct kw_driver kw_drv_xpmic = {
    .probe = xpmic_probe,
};
