/* Host tests: a layer over include/kw/drivers/watchdog.h. The watchdog of these tests is a setting (struct wdt) and has no
 * registers: every service and every start is a call of the harness, whatever watchdog the board under test has. */
#ifndef KW_TEST_WATCHDOG_H
#define KW_TEST_WATCHDOG_H
#include_next <kw/drivers/watchdog.h>

void t_wdt_feed(void);
int  t_wdt_arm(uint32_t s);
#define kw_wdt_feed()  t_wdt_feed()
#define kw_wdt_arm(s)  t_wdt_arm(s)
#endif
