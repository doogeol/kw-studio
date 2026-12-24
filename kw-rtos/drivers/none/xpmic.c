/* TEMPORARY stand-in for driver xpmic (placeholder device on an I2C bus): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/xpmic.h"

static int xpmic_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

const struct kw_driver kw_drv_xpmic = {
    .init = kw_drv_init_ok, .open = kw_drv_open_ok, .close = kw_drv_open_ok,
    .read = kw_drv_read_nosup, .write = kw_drv_write_nosup, .ioctl = kw_drv_ioctl_nosup,
    .probe = xpmic_probe,
};
