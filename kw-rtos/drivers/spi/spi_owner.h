/* The door of the flash drivers to a chip select that belongs to a flash.
 *
 * Every flash node on an SPI bus closes its chip select to the bus API (kw/drivers/spi.h): kw_spi_transfer(), kw_spi_mem() and
 * their companions refuse it, and the controller drivers refuse it once more (KW_SPI_ISSUE). The driver of that flash comes in here.
 *
 * This file is not under include/, the function has no export line, and scripts/kwcheck.py and scripts/kwlint.py let nobody else
 * name it: a loadable module or an application cannot link against it. */
#ifndef DRV_SPI_OWNER_H
#define DRV_SPI_OWNER_H

#include "devicetree_generated.h"
#include <kw/drivers/spi.h>

/* One memory command on the chip select that the devicetree gives to `owner`, a flash device. The caller holds the bus
 * (kw_spi_lock()). Bus and line are those of the generated row of `owner`, not what the caller has in RAM.
 *   KW_EPERM   owner has no row, or the caller does not hold that bus
 *   KW_EINVAL  as kw_spi_mem()
 *   KW_EGUARD  cfg->cs is not the line of the row: the copy of the driver is corrupt; a trip (kw/guard.h), nothing is sent
 *   else       the result of the controller
 * Thread or boot. */
int kw_spi_mem_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

#if KW_CFG_SIM_BUS
/* Host: one more row of kw_spi_flash_cs[], for a test that makes its flash device at run time. All 0: none. */
extern struct kw_spi_flash_cs kw_spi_test_flash;
#endif

#endif /* DRV_SPI_OWNER_H */
