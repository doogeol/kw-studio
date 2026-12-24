/* Chip "kwc4", PLACEHOLDER test chip, never a real part: kwc3 with a Cortex-M4F and the DWC_mshc host (chip.cmake). */
#ifndef KW_CHIP_KWC4_H
#define KW_CHIP_KWC4_H
#include "../kwc3/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID         0x4B74
#undef  KW_ROM_VERSION
#define KW_ROM_VERSION     0x7F74
#undef  KW_CHIP_CPU_ACCEPT
#define KW_CHIP_CPU_ACCEPT 0x00000030         /* CPU kinds 4 and 5: Cortex-M4 without and with use of the FPU */
#endif
