/* Test chip "test_m4": the memory map of kwc1 with a Cortex-M4 without FPU. It exists to build and check BL1 for this CPU and is
 * never a real part (chip ids 0x4B70..0x4B7F, contract 9.2). */
#ifndef KW_CHIP_TEST_M4_H
#define KW_CHIP_TEST_M4_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B74
#undef  KW_CHIP_CPU_KIND
#define KW_CHIP_CPU_KIND      0x04
#undef  KW_CHIP_CPU_ACCEPT
#define KW_CHIP_CPU_ACCEPT    0x00000010
#undef  KW_CHIP_VECTOR_RELAY
#define KW_CHIP_VECTOR_RELAY  0
#undef  KW_CHIP_POLL_CYCLES
#define KW_CHIP_POLL_CYCLES   6               /* estimate, low on purpose: a bound may only get longer */
#undef  KW_CHIP_LOOP_CYCLES
#define KW_CHIP_LOOP_CYCLES   8
#endif
