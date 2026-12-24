/* TEMPORARY stand-in for driver xspi (placeholder SPI controller): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include <kw/dtcfg/xspi.h>

static int xspi_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

static int xspi_isr(const struct kw_device *dev)
{
    (void)dev;
    return 0;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_spi_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_spi_ops xspi_api = { .absent = xspi_probe };

const struct kw_driver kw_drv_xspi = {
    .isr = xspi_isr, .probe = xspi_probe, .api = &xspi_api,
};
