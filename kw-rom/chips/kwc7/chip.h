/* Chip "kwc7", PLACEHOLDER test chip, never a real part: kwc3 with a Cortex-M7 (chip.cmake). */
#ifndef KW_CHIP_KWC7_H
#define KW_CHIP_KWC7_H
#include "../kwc3/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID         0x4B77
#undef  KW_ROM_VERSION
#define KW_ROM_VERSION     0x7F77
#undef  KW_CHIP_CPU_ACCEPT
#define KW_CHIP_CPU_ACCEPT 0x000001C0         /* CPU kinds 6, 7, 8: Cortex-M7 without FPU, FPv5-SP, FPv5-DP */
/* This CPU can finish two instructions per cycle: again low guesses, not measured. */
#undef  KW_CHIP_POLL_CYCLES
#define KW_CHIP_POLL_CYCLES 3
#undef  KW_CHIP_LOOP_CYCLES
#define KW_CHIP_LOOP_CYCLES 4
#endif
