/* kw-bl1 host tests: the clock controller as BL1 calls it, behind the real header. Without T_SHIPPED a variable says whether
 * the board has one (options.h). */
#ifndef T_CLOCK_H
#define T_CLOCK_H
#include_next <kw/drivers/clock.h>
#ifndef T_SHIPPED
#include "options.h"
#define kw_clock_init()          (t_opt.pll ? kw_clock_init() : 0u)
#endif
#endif
