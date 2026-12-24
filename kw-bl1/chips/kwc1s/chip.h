/* PLACEHOLDER derived chip "kwc1s": kwc1 with less RAM and a DWC_mshc eMMC host at another address. */
#ifndef KW_CHIP_KWC1S_H
#define KW_CHIP_KWC1S_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B02
#undef  KW_CHIP_CODE_SIZE
#define KW_CHIP_CODE_SIZE     0x00018000
#undef  KW_CHIP_DATA_SIZE
#define KW_CHIP_DATA_SIZE     0x0000C000
#undef  KW_CHIP_EMMC_BASE
#define KW_CHIP_EMMC_BASE     0x40018000
#endif
