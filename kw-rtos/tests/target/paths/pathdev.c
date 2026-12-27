/* Driver of the device of pathdev.h.
 * pathdev.h 장치의 드라이버. */
#include "pathdev.h"
#include <kw/dtcfg/pathdev.h>
#include <kw/kw_err.h>
#include <kw/kw_trig.h>

static int pathdev_set(const struct kw_device *dev, uint32_t value)
{
    ((struct pathdev_data *)dev->data)->value = value;
    return KW_OK;
}

static int pathdev_isr(const struct kw_device *dev)
{
    struct pathdev_data *d = dev->data;

    d->handled++;
    if (d->trig != NULL)
        kw_trig_fire(d->trig);
    return 1;
}

static int pathdev_probe(const struct kw_device *dev)
{
    ((struct pathdev_data *)dev->data)->handled = 0;
    ((struct pathdev_data *)dev->data)->trig = NULL;
    return KW_OK;
}

const struct kw_test_ops pathdev_api = { .set = pathdev_set };

const struct kw_driver kw_drv_pathdev = {
    .isr = pathdev_isr,
    .probe = pathdev_probe,
    .api = &pathdev_api,
};
