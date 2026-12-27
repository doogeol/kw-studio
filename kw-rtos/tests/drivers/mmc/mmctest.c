/* Driver of the test host "kw,sim-mmctest": see mmctest.h.
 * 테스트 호스트 "kw,sim-mmctest"의 드라이버다. mmctest.h를 참조한다. */
#include <kw/dtcfg/mmctest.h>
#include "mmctest.h"

static int mmctest_probe(const struct kw_device *dev)
{
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);

    if (r != KW_OK)
        return r;
    kw_mmc_host_init(dev);
    return KW_OK;
}

static int mmctest_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct mmctest_data *d = dev->data;
    int r = kw_mmc_pass(dev, req->opcode);

    if (r != KW_OK)
        return r;
    d->requests++;
    d->req = req;
    return d->result;
}

static int mmctest_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    struct mmctest_data *d = dev->data;
    int r = kw_mmc_pass(dev, KW_MMC_PASS_IOS);

    if (r != KW_OK)
        return r;
    d->ios_calls++;
    d->ios = ios;
    return d->result;
}

static int mmctest_card_busy(const struct kw_device *dev)
{
    struct mmctest_data *d = dev->data;

    d->busy_asked++;
    return d->result;
}

static int mmctest_hw_reset(const struct kw_device *dev)
{
    struct mmctest_data *d = dev->data;
    int r = kw_mmc_pass(dev, KW_MMC_PASS_RESET);

    if (r != KW_OK)
        return r;
    d->resets++;
    return d->result;
}

const struct kw_mmc_ops mmctest_api = {
    .request = mmctest_request, .set_ios = mmctest_set_ios, .card_busy = mmctest_card_busy, .hw_reset = mmctest_hw_reset,
};
const struct kw_driver kw_drv_mmctest = { .probe = mmctest_probe, .api = &mmctest_api };
