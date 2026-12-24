/* Driver dwcmshc ("snps,dwcmshc-sdhci"): Synopsys DWC_mshc, an eMMC host with the registers of the SD Host Controller standard.
 * Its data, and the one function that a register-level test calls directly. Everybody else uses kw/emmc.h. */
#ifndef DRV_DWCMSHC_H
#define DRV_DWCMSHC_H

#include <kw/dma_map.h>
#include <kw/drivers/mmc.h>

#define DWCMSHC_ADMA_LINES 4u           /* 4 x 127 blocks = 508 blocks per request */

struct dwcmshc_data {
    struct kw_mmc_host host;            /* first: the class finds it at dev->data */
    struct kw_mmc_req *req;             /* running request, NULL: idle. Shared with the handler, as all up to `dma` */
    uint8_t *buf;                       /* next byte that PIO moves */
    uint32_t base_hz;                   /* input of the divider: rate of clock "core" */
    uint16_t blocks;                    /* blocks still to move by PIO */
    uint16_t vendor;                    /* offset of the vendor area, 0: none */
    uint8_t  phase;                     /* what the handler waits for, SDH_PH_* of dwcmshc.c */
    uint8_t  dma;                       /* 1: the running data phase uses ADMA2 */
    uint8_t  state;                     /* what is to be undone: DWCMSHC_ST_* */
    uint8_t  reserved;
#if KW_CFG_MMC_DMA
    uint32_t buf_bus;                   /* bus address of the buffer of the running request */
    uint32_t tbl_bus;                   /* the same of adma, which stays mapped from probe() to remove() */
    KW_DMA_BUF(adma, DWCMSHC_ADMA_LINES * 8u);
#endif
};
#define DWCMSHC_ST_CLOCKS 0x01u         /* the clocks are on: only then may a register be touched */
#define DWCMSHC_ST_TABLE  0x02u         /* the descriptor table is mapped */

/* Brings the controller up from any state: reset of everything, vendor area, bus power, status enables; the card clock is off
 * afterwards. The clocks of the device are on. KW_OK; KW_ENODEV: no controller answers (its version register reads 0x0000 or
 * 0xFFFF); KW_ETIMEOUT: the reset does not end; KW_EINVAL: the rate of clock "core" is unknown. Thread. */
int dwcmshc_hw_init(const struct kw_device *dev);

#endif /* DRV_DWCMSHC_H */
