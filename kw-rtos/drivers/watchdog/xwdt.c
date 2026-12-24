/* TEMPORARY stand-in for driver xwdt (placeholder watchdog): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/xwdt.h"

static int xwdt_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_watchdog_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_watchdog_ops xwdt_api = { .absent = xwdt_probe };

const struct kw_driver kw_drv_xwdt = {
    .probe = xwdt_probe, .api = &xwdt_api,
};
