/* TEMPORARY stand-in for driver dwcmshc ("snps,dwcmshc-sdhci"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/dwcmshc.h>
#include "dwcmshc.h"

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

/* Never called: the subsystem uses a host with an attached device only. */
static int dwcmshc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    (void)dev; (void)req;
    return KW_ENODEV;
}

static int dwcmshc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    (void)dev; (void)ios;
    return KW_ENODEV;
}

static int dwcmshc_card_busy(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

const struct kw_mmc_ops dwcmshc_api = {
    .request = dwcmshc_request, .set_ios = dwcmshc_set_ios, .card_busy = dwcmshc_card_busy,
};

const struct kw_driver kw_drv_dwcmshc = {
    .isr = dwcmshc_isr, .probe = dwcmshc_probe, .api = &dwcmshc_api,
};
