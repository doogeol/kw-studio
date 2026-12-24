/* SoC "kwref_arm", PLACEHOLDER: hook functions of the SoC, C only (assembly and the linker script never include it).
 *
 * include/kw/rom.h lists the hooks and gives an empty default to every hook that is not named here. A hook this SoC implements
 * is declared here, named by a macro of the hook's name and defined in a C file of this directory, which soc.cmake lists in
 * KW_SOC_SOURCES:
 *     void kwref_arm_early_init(void);
 *     #define soc_early_init() kwref_arm_early_init()
 * Nothing is known about the chip yet, so there is no hook and no C file. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H
#endif
