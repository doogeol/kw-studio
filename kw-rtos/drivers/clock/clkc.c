/* TEMPORARY stand-in for driver clkc (placeholder clock controller): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/clkc.h>

static int clkc_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_clock_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_clock_ops clkc_api = { .absent = clkc_probe };

const struct kw_driver kw_drv_clkc = {
    .probe = clkc_probe, .api = &clkc_api,
};
