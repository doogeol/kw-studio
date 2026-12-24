/* TEMPORARY stand-in for driver spi_nor ("jedec,spi-nor"): the driver is not written yet. It lets the
 * generated tables link, and its devices answer "no such device". */
#include "kw/dtcfg/spi_nor.h"

static int spi_nor_probe(const struct kw_device *dev)
{
    (void)dev;
    return KW_ENODEV;
}

/* The header of the class, which is not written yet, has the real table. */
struct kw_flash_ops {
    int (*absent)(const struct kw_device *dev);
};
const struct kw_flash_ops spi_nor_api = { .absent = spi_nor_probe };

const struct kw_driver kw_drv_spi_nor = {
    .probe = spi_nor_probe, .api = &spi_nor_api,
};
