/* Driver of the made-up device acme,latch: writes the value of the board once.
 * 가상 장치 acme,latch의 드라이버다. 보드가 지정한 값을 한 번 쓴다. */
#include <kw/dtcfg/acme_latch.h>
#include <kw/reg.h>

static int acme_latch_probe(const struct kw_device *dev)
{
    const struct acme_latch_cfg *cfg = dev->cfg;

    kw_reg_write32(cfg->res.base, cfg->value);
    return KW_OK;
}

const struct kw_driver kw_drv_acme_latch = {
    .probe = acme_latch_probe,
};
