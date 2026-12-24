/* Driver of the Synopsys DesignWare Mobile Storage Host Controller, "snps,dw-mshc": its data, for the generated tables. */
#ifndef DRV_DW_MSHC_H
#define DRV_DW_MSHC_H

#include <stdint.h>
#include <kw/drivers/mmc.h>
#include <kw/dma_map.h>

/* Descriptors of the internal DMA. Each covers 4096 bytes: 64 blocks per request while the DMA is in use. */
#define DW_MSHC_DESCS 8u

/* Everything but the class part is private to the driver. */
struct dw_mshc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data */
    struct kw_mmc_req *req;             /* the running request, NULL: idle. Shared with the handler */
    uint8_t *buf;                       /* the next word that the handler moves */
    uint32_t words;                     /* 32-bit words that the handler still has to move */
    uint16_t fifo_depth;                /* words */
    uint16_t data_off;                  /* offset of the FIFO window */
    uint8_t  phase;                     /* DW_PH_* of dw_mshc.c */
    uint8_t  dma;                       /* 1: the internal DMA moves the data of the running request */
    uint8_t  div;                       /* CLKDIV in force; valid while host.actual_hz is not 0 */
    uint8_t  state;                     /* DW_ST_*: what probe() and resume() have switched on */
#if KW_CFG_MMC_DMA
    uint32_t buf_bus;                   /* bus address of the mapped req->buf */
    uint32_t desc_bus;                  /* bus address of desc, mapped from probe() to remove() */
    KW_DMA_BUF(desc, DW_MSHC_DESCS * 16u);
#endif
};

/* Brings the controller to its idle state: resets, FIFO thresholds, time-outs at their maximum, interrupts masked, card
 * clock off, RST_n released. The clocks of the node are on. Touches the hardware only and may run again at any time while no
 * request runs. KW_OK; KW_ENODEV: VERID reads all zeros or all ones, no controller answers; KW_ENOTSUP: the FIFO is not 32
 * bits wide; KW_EINVAL: the rate of the clock "ciu" is not known; KW_ETIMEOUT: a reset does not end or the controller does
 * not take the clock setting. Thread. */
int dw_mshc_hw_init(const struct kw_device *dev);

#endif /* DRV_DW_MSHC_H */
