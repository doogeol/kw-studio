/* TEMPORARY stand-in for driver dwcmshc ("snps,dwcmshc-sdhci"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/dwcmshc.h"

static int dwcmshc_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int dwcmshc_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_mmc_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_mmc_ops dwcmshc_api = { .absent = dwcmshc_probe };

const struct kw_driver kw_drv_dwcmshc = {
    .isr = dwcmshc_isr, .probe = dwcmshc_probe, .api = &dwcmshc_api,
};
