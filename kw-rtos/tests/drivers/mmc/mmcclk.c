/* Driver of "kw,sim-mmcclk": see mmcclk.h.
 * "kw,sim-mmcclk"의 드라이버다. mmcclk.h를 참조한다. */
#include <kw/drivers/clock.h>
#include "mmcclk.h"

int mmcclk_on[2], mmcclk_refuse[2];
uint32_t mmcclk_hz[2] = { 50000000u, MMCCLK_CIU_HZ };

void mmcclk_reset(void)
{
    mmcclk_on[0] = mmcclk_on[1] = mmcclk_refuse[0] = mmcclk_refuse[1] = 0;
    mmcclk_hz[0] = 50000000u;
    mmcclk_hz[1] = MMCCLK_CIU_HZ;
}

static int mmcclk_enable(const struct kw_device *dev, uint32_t id)
{
    int r = mmcclk_refuse[id & 1u];

    (void)dev;
    mmcclk_refuse[id & 1u] = 0;
    if (r == KW_OK)
        mmcclk_on[id & 1u]++;
    return r;
}

static int mmcclk_disable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    mmcclk_on[id & 1u]--;
    return KW_OK;
}

static uint32_t mmcclk_get_rate(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    return mmcclk_hz[id & 1u];
}

static int mmcclk_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_OK;
}

const struct kw_clock_ops mmcclk_api = { .enable = mmcclk_enable, .disable = mmcclk_disable, .get_rate = mmcclk_get_rate };
const struct kw_driver kw_drv_mmcclk = { .probe = mmcclk_probe, .api = &mmcclk_api };
