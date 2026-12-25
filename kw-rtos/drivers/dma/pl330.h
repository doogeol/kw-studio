/* Driver "pl330": Arm CoreLink DMA-330 (PL330), dts/bindings/dma/pl330.json. */
#ifndef DRV_PL330_H
#define DRV_PL330_H

#include <kw/dma_map.h>
#include <kw/drivers/dma.h>

#define PL330_SLOTS         (KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8)     /* the hardware has at most 8 channels */
/* Per channel: the longest program that the generator writes has 65 bytes, and no cache line belongs to two channels. */
#define PL330_PROG_BYTES    KW_DMA_SIZE(65u)

struct pl330_data {
    struct kw_dma_ctlr ctlr;                /* first: the class finds it here */
    uint32_t prog_bus;                      /* bus address of prog[]; 0 = not mapped yet */
    uint32_t end[PL330_SLOTS];              /* memory side of the running transfer: last address + 1 */
#if KW_CFG_DRIVER_DEBUG
    uint32_t fault[2];                      /* FTRn and CPCn of the last channel fault, read before the kill */
#endif
    uint8_t  nperiph;                       /* peripheral request interfaces, 0 = none */
    uint8_t  ns;                            /* 1: the manager is non-secure, and so are the channels */
    uint8_t  by_sar;                        /* bit n: the residue of channel n follows SARn, else DARn */
    uint8_t  copy;                          /* bit n: channel n copies memory, no request paces it */
    uint8_t  late;                          /* bit n: the DMAGO of the running transfer of channel n was not taken in time */
    /* One program per channel. The controller fetches it from here, as instructions, so this memory has to be one that it
     * can read. Mapped from the first probe that succeeds until the driver is removed. */
    uint8_t  prog[PL330_SLOTS][PL330_PROG_BYTES] __attribute__((aligned(KW_CFG_DMA_CACHE_LINE)));
};

/* Brings the controller up, whatever it did before: probe and resume. Can be repeated.
 * KW_OK; the error of kw_clk_enable(); KW_ENODEV: periph_id is not that of a DMA-330, which is also what the non-secure
 * register window of a secure manager shows, because it reads 0; KW_ENOTSUP: revision r0p0; KW_EIO: a fault of the manager
 * thread cannot be removed, or a channel that somebody has left running does not stop; the error of kw_dma_map() for the
 * programs. After an error the clock is off again, and nothing is mapped that was not mapped before the call.
 * Boot or thread, never a handler. */
int pl330_hw_init(const struct kw_device *dev);

#endif /* DRV_PL330_H */
