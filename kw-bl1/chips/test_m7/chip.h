/* Test chip "test_m7": the memory map of kwc1 with a Cortex-M7 without FPU. It exists to build and check BL1 for this CPU and is
 * never a real part (chip ids 0x4B70..0x4B7F, contract 9.2). */
#ifndef KW_CHIP_TEST_M7_H
#define KW_CHIP_TEST_M7_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B77
#undef  KW_CHIP_CPU_KIND
#define KW_CHIP_CPU_KIND      0x06
#undef  KW_CHIP_CPU_ACCEPT
#define KW_CHIP_CPU_ACCEPT    0x00000040
#undef  KW_CHIP_VECTOR_RELAY
#define KW_CHIP_VECTOR_RELAY  0
#undef  KW_CHIP_POLL_CYCLES
#define KW_CHIP_POLL_CYCLES   3               /* estimate, low on purpose: a bound may only get longer */
#undef  KW_CHIP_LOOP_CYCLES
#define KW_CHIP_LOOP_CYCLES   4
#endif
