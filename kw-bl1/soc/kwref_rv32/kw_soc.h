/* PLACEHOLDER test chip "kwref_rv32": a RISC-V chip has no reset register that BL1 could know, so it has to name its own. The
 * fence brings the request to the ROM into RAM before the reset. */
#ifndef KW_SOC_KWREF_RV32_H
#define KW_SOC_KWREF_RV32_H
#include <kwref_arm/kw_soc.h>
#define soc_reset() do { __asm__ volatile ("fence" : : : "memory"); wr32(KW_DT_SYS_BASE, 1); } while (0)
#endif
