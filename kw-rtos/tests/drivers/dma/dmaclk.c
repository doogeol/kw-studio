/* Driver of "kw,sim-dmaclk": see bindings/clock/dmaclk.json and dmaclk.h.
 * "kw,sim-dmaclk" 드라이버. bindings/clock/dmaclk.json과 dmaclk.h 참고 */
#include <kw/drivers/clock.h>
#include "dmaclk.h"

#define THE_CLOCK 7u

int dmaclk_enables, dmaclk_refuse;

static int dmaclk_enable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    if (id != THE_CLOCK)
        return KW_EINVAL;
    if (dmaclk_refuse) {
        dmaclk_refuse = 0;
        return KW_ETIMEOUT;
    }
    dmaclk_enables++;
    return KW_OK;
}

static int dmaclk_disable(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    if (id != THE_CLOCK || dmaclk_enables == 0)
        return KW_EINVAL;
    dmaclk_enables--;
    return KW_OK;
}

static uint32_t dmaclk_get_rate(const struct kw_device *dev, uint32_t id)
{
    (void)dev;
    return id == THE_CLOCK ? 8000000u : 0u;
}

static int dmaclk_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_OK;
}

const struct kw_clock_ops dmaclk_api = { .enable = dmaclk_enable, .disable = dmaclk_disable, .get_rate = dmaclk_get_rate };

const struct kw_driver kw_drv_dmaclk = { .probe = dmaclk_probe, .api = &dmaclk_api };
