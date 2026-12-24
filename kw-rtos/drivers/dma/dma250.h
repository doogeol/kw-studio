/* Per-device RAM of the driver for the Arm CoreLink DMA-250. */
#ifndef KW_DMA_DMA250_H
#define KW_DMA_DMA250_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/drivers/dma.h>

struct dma250_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it */
    uint32_t left[KW_CFG_DMA_CHANNELS];     /* bytes of the transfer that follow the command in progress */
#if KW_CFG_DRIVER_DEBUG
    uint32_t errinfo;                       /* CH_ERRINFO of the last error, read before it was cleared */
#endif
    uint8_t  bus_log2;                      /* log2 of the bytes of the widest unit (DMA_BUILDCFG0) */
    uint8_t  has_trig;                      /* 1: the build has trigger inputs */
};

/*
 * Brings the controller up: probe() and resume() of the driver. Can run again at any time at which no transfer runs.
 *   dev  the controller. Its data holds what the hardware reports: channels, bursts, width of the bus, trigger inputs.
 * Returns KW_OK; the error of kw_clk_enable(); KW_ENODEV (IIDR is not a DMA-250, or it reports more than 32 channels);
 * KW_ENOTSUP (a build with TrustZone); KW_EIO (a channel that an earlier image or the boot pin of the IP left running does
 * not stop); KW_EINVAL (the "context" region is smaller than 64 bytes per channel of the hardware). After an error the
 * clock is off again.
 * Context: boot, or the driver core (thread). Never a handler. Busy-waits at most KW_CFG_DMA_TIMEOUT_US / 2 for each
 * channel that is found running.
 */
int dma250_hw_init(const struct kw_device *dev);

#endif /* KW_DMA_DMA250_H */
