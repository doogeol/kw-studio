/* TEMPORARY stand-in for driver xi2c (placeholder I2C controller): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/xi2c.h>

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

/* The header of the class, which is not written yet, has the real table. */
struct kw_i2c_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_i2c_ops xi2c_api = { .absent = xi2c_probe };

const struct kw_driver kw_drv_xi2c = {
    .isr = xi2c_isr, .probe = xi2c_probe, .api = &xi2c_api,
};
