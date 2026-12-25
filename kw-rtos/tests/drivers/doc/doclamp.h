/* The class of the example in doc/drivers/model.md, and the data of its driver. The number and the name of the class are those
 * that the tree keeps for tests: struct kw_test_ops. The hardware is INVENTED. */
#ifndef DOCLAMP_H
#define DOCLAMP_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>

/* doc:begin class */
struct kw_test_ops {                                        /* what a driver of the class can do */
    int (*set)(const struct kw_device *dev, uint32_t level);        /* mandatory: comes first */
    int (*get)(const struct kw_device *dev, uint32_t *level);       /* optional: may be NULL */
};

KW_THIN int kw_lamp_set(const struct kw_device *dev, uint32_t level);
KW_THIN int kw_lamp_get(const struct kw_device *dev, uint32_t *level);

#ifndef KW_MODULE_BUILD
KW_THIN int kw_lamp_set(const struct kw_device *dev, uint32_t level)
{
    return KW_API(dev, struct kw_test_ops)->set(dev, level);        /* the one jump */
}
KW_THIN int kw_lamp_get(const struct kw_device *dev, uint32_t *level)
{
    const struct kw_test_ops *ops = KW_API(dev, struct kw_test_ops);

    return ops->get != NULL ? ops->get(dev, level) : KW_ENOTSUP;
}
#endif
/* doc:end class */

struct doclamp_data {
    kw_drv_mutex_t lock;
};

#endif /* DOCLAMP_H */
