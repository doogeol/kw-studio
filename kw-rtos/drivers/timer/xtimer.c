/* TEMPORARY stand-in for driver xtimer (placeholder hardware timer): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/xtimer.h"

static int xtimer_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int xtimer_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_timer_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_timer_ops xtimer_api = { .absent = xtimer_probe };

const struct kw_driver kw_drv_xtimer = {
    .isr = xtimer_isr, .probe = xtimer_probe, .api = &xtimer_api,
};
