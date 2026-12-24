/* TEMPORARY stand-in for driver pl080 ("arm,pl080"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/pl080.h"

static int pl080_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int pl080_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

const struct kw_driver kw_drv_pl080 = {
    .init = kw_drv_init_ok, .open = kw_drv_open_ok, .close = kw_drv_open_ok,
    .read = kw_drv_read_nosup, .write = kw_drv_write_nosup, .ioctl = kw_drv_ioctl_nosup,
    .probe = pl080_probe, .isr = pl080_isr,
};
