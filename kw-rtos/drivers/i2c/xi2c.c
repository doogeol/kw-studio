/* TEMPORARY stand-in for driver xi2c (placeholder I2C controller): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/xi2c.h"

static int xi2c_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int xi2c_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

const struct kw_driver kw_drv_xi2c = {
    .init = kw_drv_init_ok, .open = kw_drv_open_ok, .close = kw_drv_open_ok,
    .read = kw_drv_read_nosup, .write = kw_drv_write_nosup, .ioctl = kw_drv_ioctl_nosup,
    .probe = xi2c_probe, .isr = xi2c_isr,
};
