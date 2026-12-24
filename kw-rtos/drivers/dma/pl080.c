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

/* The header of the class, which is not written yet, has the real table. */
struct kw_dma_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_dma_ops pl080_api = { .absent = pl080_probe };

const struct kw_driver kw_drv_pl080 = {
    .isr = pl080_isr, .probe = pl080_probe, .api = &pl080_api,
};
