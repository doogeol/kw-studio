/* Stand-in for the header of class "clock", as far as the example of doc/drivers.md needs it. It comes last on the
 * include path: the real header wins as soon as the clock drivers bring it. */
#ifndef KW_DRIVERS_CLOCK_H
#define KW_DRIVERS_CLOCK_H

#include "kw/device.h"

struct kw_clock_ops {
    int      (*enable)(const struct kw_device *dev, uint32_t id);
    int      (*disable)(const struct kw_device *dev, uint32_t id);
    uint32_t (*get_rate)(const struct kw_device *dev, uint32_t id);
};

static inline int kw_clk_enable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : KW_CLASS_OPS(clk->dev, struct kw_clock_ops)->enable(clk->dev, clk->id);
}
static inline int kw_clk_disable(const struct kw_clk_ref *clk)
{
    return clk->dev == NULL ? KW_OK : KW_CLASS_OPS(clk->dev, struct kw_clock_ops)->disable(clk->dev, clk->id);
}

#endif /* KW_DRIVERS_CLOCK_H */
