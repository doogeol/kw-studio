/* Driver of the test device (port_irq.h).
 * 테스트 장치의 드라이버다(port_irq.h). */
#include "port_irq.h"
#include <kw/dtcfg/port_irq.h>
#include <kw/kw_err.h>

static int port_irq_isr(const struct kw_device *dev)
{
    struct port_irq_data *d = dev->data;
    void (*inside)(void) = d->inside;

    d->runs++;
    if (inside != NULL)
        inside();
    return 1;
}

static int port_irq_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_OK;
}

static void port_irq_remove(const struct kw_device *dev) { (void)dev; }

const struct kw_driver kw_drv_port_irq = { .isr = port_irq_isr, .probe = port_irq_probe, .remove = port_irq_remove };
