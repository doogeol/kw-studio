/* A device of class "test" whose operations do nothing, so that the instructions of a call are those of the way to the
 * driver. */
#ifndef PATHDEV_H
#define PATHDEV_H

#include <kw/device.h>
#include <kw/linker.h>

struct kw_trig;

struct pathdev_data {
    struct kw_trig *trig;               /* its next frame starts in the interrupt handler; NULL: none */
    uint32_t handled;                   /* calls of the interrupt handler */
    uint32_t value;                     /* last argument of kw_path_set() */
};

struct kw_test_ops {
    int (*set)(const struct kw_device *dev, uint32_t value);
};

/* Hands the value to the driver. KW_OK. Any context. */
KW_THIN int kw_path_set(const struct kw_device *dev, uint32_t value);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_path_set(const struct kw_device *dev, uint32_t value)
{
    return KW_API(dev, struct kw_test_ops)->set(dev, value);
}
#endif

#endif /* PATHDEV_H */
