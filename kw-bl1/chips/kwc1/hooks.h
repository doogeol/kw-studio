/* PLACEHOLDER chip "kwc1": the hook functions this chip implements, for C only.
 *
 * A hook exists only if it is named here by a macro of its own name; everything else gets the default of src/bl1.h,
 * which also says what each hook has to do. A derived chip without a hooks.h of its own uses this file. */
#ifndef KW_HOOKS_KWC1_H
#define KW_HOOKS_KWC1_H
#include <stdint.h>
#include <chip.h>

void kwc1_fixups(uint32_t rom);
#define chip_fixups(rom) kwc1_fixups(rom)

uint32_t kwc1_clock_init(void);
#if KW_CHIP_PLL_HZ                      /* without a target the clock tree is left alone */
#define chip_clock_init() kwc1_clock_init()
#endif
#endif
