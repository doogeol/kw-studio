/* Chip "kwc1s", PLACEHOLDER derived chip: kwc1 with less RAM, one core, and DWC_mshc (chip.cmake) at another address in
 * place of DW MSHC. */
#ifndef KW_CHIP_KWC1S_H
#define KW_CHIP_KWC1S_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID        0x4B02
#undef  KW_ROM_VERSION
#define KW_ROM_VERSION    3                   /* one register across all chips: contract 9.2 */
#undef  KW_CHIP_CODE_SIZE
#define KW_CHIP_CODE_SIZE 0x00018000
#undef  KW_CHIP_DATA_SIZE
#define KW_CHIP_DATA_SIZE 0x0000C000
#undef  KW_CHIP_CORES
#define KW_CHIP_CORES     1
#undef  KW_CHIP_EMMC_BASE
#define KW_CHIP_EMMC_BASE 0x40018000
#endif
