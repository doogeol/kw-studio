/* TEMPORARY stand-in for driver dw_mshc ("snps,dw-mshc"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/dw_mshc.h>

static int dw_mshc_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int dw_mshc_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_mmc_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_mmc_ops dw_mshc_api = { .absent = dw_mshc_probe };

const struct kw_driver kw_drv_dw_mshc = {
    .isr = dw_mshc_isr, .probe = dw_mshc_probe, .api = &dw_mshc_api,
};
