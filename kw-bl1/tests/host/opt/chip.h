/* kw-bl1 host tests: the chip under test. The base of code RAM becomes a variable; the PLL gets a target, so that the
 * clock code of the chip is compiled. The cycle counts grow with the clock: a millisecond stays about 900 polls. */
#ifndef T_CHIP_H
#define T_CHIP_H
#include_next <chip.h>
#ifndef T_SHIPPED
#include "options.h"
#undef  KW_CHIP_CODE_BASE
#define KW_CHIP_CODE_BASE    t_opt.code_base
#undef  KW_CHIP_CLOCK_HZ
#define KW_CHIP_CLOCK_HZ     48000000
#undef  KW_CHIP_PLL_HZ
#define KW_CHIP_PLL_HZ       48000000
#undef  KW_CHIP_POLL_CYCLES
#define KW_CHIP_POLL_CYCLES  54
#undef  KW_CHIP_LOOP_CYCLES
#define KW_CHIP_LOOP_CYCLES  84
#endif
#endif
