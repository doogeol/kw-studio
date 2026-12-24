/* Synopsys DWC_mshc: registers of the SD Host Controller standard at their natural widths, and the two of the vendor area
 * that the driver uses. The width of a register is the width of its access: a wider read-modify-write would clear status bits
 * (0x30), launch a command again (0x0C) or write a neighbour. */
#ifndef DRV_DWCMSHC_REGS_H
#define DRV_DWCMSHC_REGS_H

#include <kw/reg.h>

#define SDH_BLKSZ       0x04u           /* 16: block size */
#define SDH_BLKCNT      0x06u           /* 16: block count */
#define SDH_ARG         0x08u           /* 32: argument */
#define SDH_XFER_CMD    0x0Cu           /* 32: transfer mode | command << 16; the write of its last byte launches */
#define SDH_TM_DMA          0x0001u     /* transfer mode: DMA enable */
#define SDH_TM_BCE          0x0002u     /* block count enable */
#define SDH_TM_READ         0x0010u     /* card to host */
#define SDH_TM_MULTI        0x0020u     /* multiple blocks */
#define SDH_CMD_RSP_136     0x0001u     /* command: response type */
#define SDH_CMD_RSP_48      0x0002u
#define SDH_CMD_CRC         0x0008u     /* check the CRC of the response */
#define SDH_CMD_INDEX       0x0010u     /* check the index in the response */
#define SDH_CMD_DATA        0x0020u     /* a data phase follows */
#define SDH_RESP(n)     (0x10u + 4u * (n))      /* 32: response, bits R[39:8], or R[127:8] over all four */
#define SDH_BUF         0x20u           /* 32: buffer data port */
#define SDH_PSTATE      0x24u           /* 32: present state */
#define SDH_PS_INHIBIT_CMD  KW_BIT(0)
#define SDH_PS_INHIBIT_DAT  KW_BIT(1)
#define SDH_PS_DAT0         KW_BIT(20)  /* level of DAT0 */
#define SDH_HC1         0x28u           /* 8: host control 1 */
#define SDH_HC1_4BIT        0x02u
#define SDH_HC1_HS          0x04u
#define SDH_HC1_ADMA2       0x10u       /* DMA select: ADMA2 with 32-bit addresses */
#define SDH_HC1_8BIT        0x20u
#define SDH_HC1_CD_TEST     0xC0u       /* the test level "inserted" replaces the card-detect pin */
#define SDH_PWR         0x29u           /* 8: power control */
#define SDH_PWR_ON          0x01u
#define SDH_CLK         0x2Cu           /* 16: clock control; divider bits 7:0 in 15:8, 9:8 in 7:6 */
#define SDH_CLK_INT_EN      0x0001u
#define SDH_CLK_STABLE      0x0002u
#define SDH_CLK_SD_EN       0x0004u
#define SDH_CLK_PLL_EN      0x0008u
#define SDH_CLK_DIV_MAX     0x3FFu
#define SDH_TOUT        0x2Eu           /* 8: data time-out, 2^(13 + n) periods of TMCLK */
#define SDH_TOUT_MAX        0x0Eu
#define SDH_SWRST       0x2Fu           /* 8: software reset, a bit reads 1 until the reset is done */
#define SDH_RST_ALL         0x01u
#define SDH_RST_CMD         0x02u
#define SDH_RST_DAT         0x04u
#define SDH_NIS         0x30u           /* 16: normal interrupt status, write 1 to clear */
#define SDH_NIS_CMD         0x0001u     /* command complete */
#define SDH_NIS_XFER        0x0002u     /* transfer complete */
#define SDH_NIS_WR_READY    0x0010u     /* the buffer takes a block */
#define SDH_NIS_RD_READY    0x0020u     /* the buffer holds a block */
#define SDH_NIS_ERR         0x8000u     /* read-only: a bit of EIS is set */
#define SDH_NIS_ALL         0x7FFFu
#define SDH_EIS         0x32u           /* 16: error interrupt status, write 1 to clear */
#define SDH_EIS_CMD_TOUT    0x0001u
#define SDH_EIS_CMD_CRC     0x0002u
#define SDH_EIS_CMD_BAD     0x000Cu     /* end bit, index */
#define SDH_EIS_CMD_GROUP   0x000Fu
#define SDH_EIS_DAT_TOUT    0x0010u
#define SDH_EIS_DAT_CRC     0x0020u
#define SDH_EIS_DAT_END     0x0040u
#define SDH_EIS_DAT_GROUP   0x0070u
#define SDH_EIS_ADMA        0x0200u
#define SDH_EIS_ALL         0xFFFFu
#define SDH_NIE         0x34u           /* 16: status enables: without its bit an event does not reach NIS or EIS */
#define SDH_EIE         0x36u
#define SDH_NSIG        0x38u           /* 16: signal enables: status bits that drive the interrupt line */
#define SDH_ESIG        0x3Au
#define SDH_NIE_PIO         0x0033u     /* what a request listens to, for both kinds of enables */
#define SDH_NIE_DMA         0x0003u
#define SDH_EIE_ALL         0x027Fu
#define SDH_EIE_WRITE       (SDH_EIE_ALL & ~SDH_EIS_DAT_TOUT)
#define SDH_HC2         0x3Eu           /* 16: host control 2 */
#define SDH_HC2_MODE        0x0007u     /* for eMMC: 0 legacy, 1 high speed SDR */
#define SDH_HC2_MODE_HS     0x0001u
#define SDH_CAPS        0x40u           /* 32: capabilities, low word */
#define SDH_CAP_ADMA2       KW_BIT(19)
#define SDH_ADMA_ADDR   0x58u           /* 32: descriptor table */
#define SDH_VENDOR_PTR  0xE8u           /* 16: offset of the vendor area in bits 11:0 */
#define SDH_VERSION     0xFEu           /* 16 */

/* Vendor area. */
#define SDH_V_EMMC_CTRL 0x2Cu           /* 16 */
#define SDH_V_EMMC_CARD_IS_EMMC 0x0001u
#define SDH_V_EMMC_RST_N        0x0004u /* level of the reset pin */
#define SDH_V_EMMC_RST_N_OE     0x0008u /* the pin is driven */

/* A line of an ADMA2 table: two words, attributes | bytes << 16 and the bus address. */
#define SDH_ADMA_LINE   0x21u           /* transfer data, valid */
#define SDH_ADMA_END    0x02u

#endif /* DRV_DWCMSHC_REGS_H */
