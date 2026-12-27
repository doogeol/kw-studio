/* kw-bl1 host tests: time and a watchdog.
 *
 * Time comes from the register accesses. now_ms() counts each as the shortest turn of a poll loop: by this clock a
 * bound of BL1 lasts exactly its nominal time, on a chip never less. The watchdog reckons with slow accesses, and with
 * the code that makes none: the calls of kw_wdt_feed() name the function they come from, so a millisecond of delay
 * and the CRC of 4 KiB are charged when they begin. 50 ms without a kick in any start is a failure.
 * kw-bl1 호스트 테스트의 시간과 워치독이다. 레지스터 접근을 기준으로 시간을 잰다. now_ms()는 한 번 접근할 때마다 가장 짧은
 * 폴링 루프 한 바퀴의 시간을 더한다. 이 기준에서 BL1의 시간 한도는 명목값과 같고 실제 칩에서는 이보다 짧지 않다. 워치독은 느린
 * 접근과 접근하지 않는 코드도 고려한다. kw_wdt_feed() 호출에 호출자 이름이 들어가므로 1밀리초 지연과 4 KiB CRC 계산은 시작할
 * 때 시간을 더한다. 어떤 시작에서든 50 ms 동안 워치독을 갱신하지 않으면 실패다. */
#include "host.h"

#define WDT_US     50000u
#define SLOW_NS    2250u                /* an access on a CPU of 8 MHz: 18 cycles, twice the shortest turn
                                         * 8 MHz CPU에서 한 번 접근하는 데 18사이클이 걸린다. 가장 짧은 루프 한 바퀴의 두 배다. */
#define CRC_US     12000u               /* CRC of 4096 bytes at 8 MHz, 24 cycles per byte
                                         * 8 MHz에서 4096바이트의 CRC 계산에 바이트당 24사이클이 걸린다. */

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
    return (double)poll_cycles / (KW_DT_CLOCK_HZ / 1000) + delay_ms;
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
    poll_cycles += KW_DT_POLL_CYCLES;
    since_kick_ns += SLOW_NS;
    check();
}

void t_wdt_feed(const char *function)
{
    kicks_seen++;
    check();
    since_kick_ns = 0;
    if (!strcmp(function, "kw_delay_ms")) {
        delay_ms++;
        since_kick_ns = 1000u * 1000u;
    } else if (!strcmp(function, "kw_crc32")) {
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
