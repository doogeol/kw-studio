/* TEMPORARY stand-in for driver xuart (placeholder UART): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/xuart.h"

static int xuart_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int xuart_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_serial_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_serial_ops xuart_api = { .absent = xuart_probe };

const struct kw_driver kw_drv_xuart = {
    .isr = xuart_isr, .probe = xuart_probe, .api = &xuart_api,
};
