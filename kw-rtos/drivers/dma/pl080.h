/* Arm PrimeCell DMA controllers PL080 and PL081: the RAM of a device and its start. See kw/drivers/dma.h for the use. */
#ifndef KW_DMA_PL080_H
#define KW_DMA_PL080_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/drivers/dma.h>
#if KW_CFG_PL080_LLI > 0
#include <kw/dma_map.h>
#endif

/* Channels that the driver can serve: the controller has at most 8. */
#define PL080_SLOTS (KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8)

/* Protected by ctlr.lock. */
struct pl080_data {
    struct kw_dma_ctlr ctlr;                /* first: the class core uses it */
#if KW_CFG_PL080_LLI > 0
    uint32_t lli_bus;                       /* bus address of lli[]; 0 = not mapped yet */
    uint16_t lli_free;                      /* bit i = 1: list item i is free */
    uint16_t lli_used[PL080_SLOTS];         /* the items of the present chain of each channel, or of its last one */
    /* Item i = lli[4 i .. 4 i + 3] = SrcAddr, DestAddr, LLI, Control. The controller reads them. */
    uint32_t lli[KW_DMA_SIZE(16u * KW_CFG_PL080_LLI) / 4u] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
#endif
};

/* Brings the controller up: `probe` and `resume` of the driver, so it can run again at any time while no transfer runs.
 * Channels that something before this firmware left running are stopped.
 * KW_OK; the error of kw_clk_enable(); KW_ENODEV: the identification registers do not belong to the IP that the node names, or
 * report more than 8 channels; KW_EINVAL: the node asks for bus master 2 of a controller that has one; KW_EIO: a channel does
 * not stop; the error of kw_dma_map() for the list items. After an error the clock is off again and nothing is mapped.
 * Thread or boot. */
int pl080_hw_init(const struct kw_device *dev);

#endif /* KW_DMA_PL080_H */
