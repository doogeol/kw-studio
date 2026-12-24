/* Stand-in for the header of class "clock", as far as the example of doc/drivers.md needs it. It comes last on the
 * include path: the real header wins as soon as the clock drivers bring it. */
#ifndef KW_DRIVERS_CLOCK_H
#define KW_DRIVERS_CLOCK_H

#include "kw/device.h"
#include "kw/linker.h"

struct kw_clock_ops {
    int      (*enable)(const struct kw_device *dev, uint32_t id);
    int      (*disable)(const struct kw_device *dev, uint32_t id);
    uint32_t (*get_rate)(const struct kw_device *dev, uint32_t id);
};

KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id);
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_clkdev_enable(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->enable(dev, id);
}
KW_THIN int kw_clkdev_disable(const struct kw_device *dev, uint32_t id)
{
    return KW_API(dev, struct kw_clock_ops)->disable(dev, id);
}
#endif

static inline int kw_clk_enable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_enable(clk->dev, clk->id);
}
static inline int kw_clk_disable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : kw_clkdev_disable(clk->dev, clk->id);
}

#endif /* KW_DRIVERS_CLOCK_H */
