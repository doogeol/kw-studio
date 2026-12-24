/* kw-rom, test only: the two watchdog hooks of hooks.h in this directory, on invented registers. */
#include "rom.h"
#define WDT_KICK 0x40040000u            /* a write serves the watchdog */
#define WDT_RUN  0x40040004u            /* write n: start it with n seconds; read: 1 = it runs */

void test_wdt_kick(void)
{
    wr32(WDT_KICK, 1);
}

int test_wdt_arm(uint32_t seconds)
{
    if (seconds)
        wr32(WDT_RUN, seconds);
    return (int)rd32(WDT_RUN);
}
