#ifndef COST_H
#define COST_H
#include <kw/device.h>
#include <kw/linker.h>

struct cost_ops {
    int (*go)(const struct kw_device *dev, uint32_t v);
};
extern const struct kw_device *const cost_dev;
int cost_drv_go(const struct kw_device *dev, uint32_t v);
KW_THIN int cost_go(const struct kw_device *dev, uint32_t v) { return KW_API(dev, struct cost_ops)->go(dev, v); }
#endif
