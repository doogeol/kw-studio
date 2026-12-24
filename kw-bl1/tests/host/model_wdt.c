/* kw-bl1 host tests: time and a watchdog.
 *
 * Time comes from the register accesses. now_ms() counts each as the shortest turn of a poll loop: by this clock a
 * bound of BL1 lasts exactly its nominal time, on a chip never less. The watchdog reckons with slow accesses, and with
 * the code that makes none: the calls of chip_wdt_kick() name the function they come from, so a millisecond of delay
 * and the CRC of 4 KiB are charged when they begin. 50 ms without a kick in any start is a failure. */
#include "host.h"

#define WDT_US     50000u
#define SLOW_NS    2250u                /* an access on a CPU of 8 MHz: 18 cycles, twice the shortest turn */
#define CRC_US     12000u               /* CRC of 4096 bytes at 8 MHz, 24 cycles per byte */

struct wdt_seen wdt_seen;
uint32_t kicks_seen;
static uint64_t poll_cycles, since_kick_ns;
static uint32_t delay_ms;
static int bitten;

void wdt_start(void)
{
    memset(&wdt_seen, 0, sizeof(wdt_seen));
    poll_cycles = since_kick_ns = delay_ms = 0;
    bitten = 0;
}

double now_ms(void)
{
    return (double)poll_cycles / (KW_CHIP_CLOCK_HZ / 1000) + delay_ms;
}

static void check(void)
{
    if (since_kick_ns > WDT_US * 1000ull && !bitten) {
        bitten = 1;
        t_fail("a watchdog of 50 ms resets the chip inside BL1");
    }
}

void wdt_access(void)
{
    poll_cycles += KW_CHIP_POLL_CYCLES;
    since_kick_ns += SLOW_NS;
    check();
}

void t_wdt_kick(const char *function)
{
    kicks_seen++;
    check();
    since_kick_ns = 0;
    if (!strcmp(function, "bl1_delay_ms")) {
        delay_ms++;
        since_kick_ns = 1000u * 1000u;
    } else if (!strcmp(function, "bl1_crc32")) {
        since_kick_ns = CRC_US * 1000u;
    }
}

#ifndef T_SHIPPED
int t_wdt_arm(uint32_t seconds)
{
    wdt_seen.calls++;
    CHECK(seconds < 256, "watchdog armed with %u s", seconds);
    if (t_opt.wdt_present && seconds)
        wdt_seen.armed_s = seconds;
    return t_opt.wdt_running || wdt_seen.armed_s;
}
#endif
