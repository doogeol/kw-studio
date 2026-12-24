/* PLACEHOLDER chip "kwref_arm": the hook functions this chip implements, for C only.
 *
 * A hook exists only if it is named here by a macro of its own name; everything else gets the default of include/kw/bl1.h,
 * which also says what each hook has to do. A derived chip without a kw_soc.h of its own uses this file. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H
#include <stdint.h>

void kwref_arm_fixups(uint32_t rom);
#define soc_fixups(rom) kwref_arm_fixups(rom)
#endif
