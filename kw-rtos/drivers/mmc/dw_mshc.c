/* TEMPORARY stand-in for driver dw_mshc ("snps,dw-mshc"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/dw_mshc.h>
#include "dw_mshc.h"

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

/* Never called: the subsystem uses a host with an attached device only. */
static int dw_mshc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    (void)dev; (void)req;
    return KW_ENODEV;
}

static int dw_mshc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    (void)dev; (void)ios;
    return KW_ENODEV;
}

static int dw_mshc_card_busy(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

const struct kw_mmc_ops dw_mshc_api = {
    .request = dw_mshc_request, .set_ios = dw_mshc_set_ios, .card_busy = dw_mshc_card_busy,
};

const struct kw_driver kw_drv_dw_mshc = {
    .isr = dw_mshc_isr, .probe = dw_mshc_probe, .api = &dw_mshc_api,
};
