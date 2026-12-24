/* kw-bl1 host tests: the watchdog as BL1 calls it, behind the real header. Serving it also is the clock of the device models,
 * which charges the time that passes without a register access to the function that spends it. So kw_wdt_feed() has to be a
 * macro: __func__ is then the caller. Without T_SHIPPED there is a watchdog that can be started (options.h). */
#ifndef T_WATCHDOG_H
#define T_WATCHDOG_H
#include_next <kw/drivers/watchdog.h>
void t_wdt_feed(const char *function);
#define kw_wdt_feed()            t_wdt_feed(__func__)
#ifndef T_SHIPPED
int  t_wdt_arm(uint32_t seconds);
#define kw_wdt_arm(s)            t_wdt_arm(s)
#endif
#endif
