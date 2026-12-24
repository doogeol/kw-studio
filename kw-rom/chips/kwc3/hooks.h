/* Chip "kwc3", PLACEHOLDER test chip: hook functions of the chip, C only (assembly never includes it).
 *
 * src/rom.h lists the hooks and gives an empty default to every hook that is not named here. A hook this chip implements
 * is declared here, named by a macro of the hook's name and defined in hooks.c of this directory:
 *     void kwc3_wdt_kick(void);
 *     #define chip_wdt_kick() kwc3_wdt_kick()
 * Nothing is known about the chip yet, so there is no hook and no hooks.c. */
#ifndef KW_HOOKS_KWC3_H
#define KW_HOOKS_KWC3_H
#endif
