/* kw-rom, test only: stands before the chip's directory on the include path and adds a watchdog with invented registers
 * to whatever chip is under test. The reference chips have none, because the real IP is unknown; with this header the
 * unchanged sources of src/ are built into a second ROM that shows whether a watchdog would be served in time.
 * Model: class Watchdog of tests/sim/devices.py. */
#ifndef KW_TEST_WDT_HOOKS_H
#define KW_TEST_WDT_HOOKS_H
#include_next <hooks.h>                 /* the hooks of the chip itself */
#include <stdint.h>
void test_wdt_kick(void);
int  test_wdt_arm(uint32_t seconds);
#undef  chip_wdt_kick
#define chip_wdt_kick()  test_wdt_kick()
#undef  chip_wdt_arm
#define chip_wdt_arm(s)  test_wdt_arm(s)
#endif
