/* Chip "kwc1_r1", PLACEHOLDER silicon revision of kwc1 with one (invented) erratum. A revision keeps the chip id: images
 * run on it unchanged. It has a mask of its own and therefore a ROM version of its own. */
#ifndef KW_CHIP_KWC1_R1_H
#define KW_CHIP_KWC1_R1_H
#include "../kwc1/chip.h"
#undef  KW_ROM_VERSION
#define KW_ROM_VERSION 2                      /* one register across all chips: contract 9.2 */
#undef  KW_CHIP_ERRATUM_EMMC_RESET_TWICE
#define KW_CHIP_ERRATUM_EMMC_RESET_TWICE 1
#endif
