/* TEMPORARY stand-in for driver xspmi (placeholder SPMI controller): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/xspmi.h>

static int xspmi_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int xspmi_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_spmi_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_spmi_ops xspmi_api = { .absent = xspmi_probe };

const struct kw_driver kw_drv_xspmi = {
    .isr = xspmi_isr, .probe = xspmi_probe, .api = &xspmi_api,
};
