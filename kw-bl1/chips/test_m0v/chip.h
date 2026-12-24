/* Test chip "test_m0v": kwc1 with a vector base register (VTOR) and a PLL target. A Cortex-M0 has no VTOR; the chip stands
 * for the CPUs that have one. Their entry and jump are the same ARMv6-M instructions, but the simulator of tests/m0sim
 * cannot run the rest of a BL1 built for them. Never a real part (chip ids 0x4B70..0x4B7F, contract 9.2). */
#ifndef KW_CHIP_TEST_M0V_H
#define KW_CHIP_TEST_M0V_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B70
#undef  KW_CHIP_VECTOR_RELAY
#define KW_CHIP_VECTOR_RELAY  0
#undef  KW_CHIP_PLL_HZ
#define KW_CHIP_PLL_HZ        8000000         /* the clock set-up of the base runs; the speed stays that of the reset */
#endif
