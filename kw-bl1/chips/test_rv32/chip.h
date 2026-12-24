/* Test chip "test_rv32": the memory map of kwc1 with an RV32IMC core. It exists for the RISC-V drafts of BL1 and is
 * never a real part (chip ids 0x4B70..0x4B7F, contract 9.2). */
#ifndef KW_CHIP_TEST_RV32_H
#define KW_CHIP_TEST_RV32_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID            0x4B7A
#undef  KW_CHIP_CPU_KIND
#define KW_CHIP_CPU_KIND      0x10
#undef  KW_CHIP_CPU_ACCEPT
#define KW_CHIP_CPU_ACCEPT    0x00010000
#undef  KW_CHIP_VECTOR_RELAY
#define KW_CHIP_VECTOR_RELAY  0
#undef  KW_CHIP_POLL_CYCLES
#define KW_CHIP_POLL_CYCLES   3               /* estimate, low on purpose: a bound may only get longer */
#undef  KW_CHIP_LOOP_CYCLES
#define KW_CHIP_LOOP_CYCLES   4
#define KW_CHIP_RESET_REG     0x40050000      /* PLACEHOLDER: writing 1 resets the system */
#endif
