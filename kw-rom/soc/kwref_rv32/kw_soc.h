/* SoC "kwref_rv32", PLACEHOLDER test chip: hook functions of the SoC, C only. include/kw/rom.h lists the hooks.
 * A RISC-V core has no reset request of its own, so the SoC must name one, soc_reset(): here an invented register. */
#ifndef KW_SOC_KWREF_RV32_H
#define KW_SOC_KWREF_RV32_H
#define soc_reset() wr32(KW_DT_SYS_BASE + 0x10u, 1u)
#endif
