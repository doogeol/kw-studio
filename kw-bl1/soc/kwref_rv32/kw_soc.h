/* PLACEHOLDER test chip "kwref_rv32": a RISC-V chip has no reset register that BL1 could know, so it has to name its own. The
 * fence brings the request to the ROM into RAM before the reset.
 * 가상 테스트 칩 "kwref_rv32"다. RISC-V 칩에는 BL1이 미리 알 수 있는 리셋 레지스터가 없어 칩이 직접 지정해야 한다. fence로
 * 리셋 전에 ROM에 보낼 요청을 RAM에 반영한다. */
#ifndef KW_SOC_KWREF_RV32_H
#define KW_SOC_KWREF_RV32_H
#include <kwref_arm/kw_soc.h>
#define soc_reset() do { __asm__ volatile ("fence" : : : "memory"); wr32(KW_DT_SYS_BASE, 1); } while (0)
#endif
