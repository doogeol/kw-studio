/* The door of an SPI controller with a flash to a DMA channel.
 *
 * The registers of such a controller are closed to DMA (kw/drivers/dma.h): kw_dma_start() refuses them, and the drivers of the DMA
 * controllers refuse them once more (KW_DMA_ISSUE). The data phases of the flash still go by DMA. They come in here, and the one
 * thing that is open for them is the data register, for the channels that the node of the SPI controller names in its `dmas`: the
 * rows of kw_dma_grants[], made by the generator from the key "dma-data" of the binding.
 *
 * This file is not under include/, the function has no export line, and scripts/kwcheck.py and scripts/kwlint.py let nobody but
 * drivers/spi/spi_dma.c name it: a loadable module or an application cannot link against it. */
#ifndef DRV_DMA_OWNER_H
#define DRV_DMA_OWNER_H

#include "devicetree_generated.h"
#include <kw/drivers/dma.h>

#if KW_DT_DMA_GRANTS > 0
#include "spi/spi_owner.h"

/* kw_dma_start() for a data phase of an SPI controller. A transfer whose device side is not closed IS kw_dma_start(): the data
 * register of a controller without a flash. For the others the row says which bus the caller has to hold.
 *   KW_EPERM   the transfer is a row, and the caller does not hold that bus (a handler never does): no trip, nothing touched
 *   KW_EGUARD  no row: another register, channel, controller or direction: a trip (kw/guard.h), nothing touched
 *   else       as kw_dma_start()
 * *x belongs to the caller alone, on its stack: kw_dma_start() takes a copy, this does not.
 * Thread or boot. */
int kw_dma_start_owner(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x);
#else
static inline int kw_dma_start_owner(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    return kw_dma_start(dev, chan, x);
}
#endif

#endif /* DRV_DMA_OWNER_H */
