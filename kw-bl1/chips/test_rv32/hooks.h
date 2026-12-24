/* Test chip "test_rv32": a RISC-V chip has no reset register that BL1 could know, so it has to name its own. The fence
 * brings the request to the ROM into RAM before the reset. */
#ifndef KW_HOOKS_TEST_RV32_H
#define KW_HOOKS_TEST_RV32_H
#include "../kwc1/hooks.h"
#define chip_reset() do { __asm__ volatile ("fence" : : : "memory"); wr32(KW_CHIP_RESET_REG, 1); } while (0)
#endif
