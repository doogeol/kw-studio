/* Host tests: watchdog of the chip, behind kw_wdt_feed() and kw_wdt_arm() (harness/env/). It fires, which is a failure of
 * the test, when it was not served within its period.
 * 호스트 테스트에서 kw_wdt_feed()와 kw_wdt_arm()(harness/env/) 뒤의 칩 watchdog을 모델링한다. 주기 안에 갱신하지 않으면
 * 발동하고 테스트는 실패한다. */
#include "harness.h"

struct wdt wdt, wdt_default = { WDT_ABSENT, 50 };
static uint64_t limit;                  /* cycles between two services, 0 = not running
                                         * 두 갱신 사이의 사이클 수로 0이면 동작하지 않는다 */
static uint64_t last;

void wdt_reset(void)
{
    limit = wdt.kind == WDT_FROM_RESET ? MS(wdt.period_ms) : 0;
    last = 0;
}

void wdt_time(void)
{
    if (limit && now - last > limit) {
        limit = 0;                      /* one message is enough / 메시지 하나면 충분하다 */
        t_fail("the watchdog fired at %u ms, %u ms after its last service (devices %s)", (unsigned)(now / MS(1)),
               (unsigned)((now - last) / MS(1)), run.touched);
    }
}

void wdt_service(void)
{
    last = now;
}

int wdt_running(void)
{
    return limit != 0;
}

int t_wdt_arm(uint32_t s)
{
    run.arms++;
    run.arm_s = s;
    CHECK(s < 256, "kw_wdt_arm() gets %u seconds", s);
    if (wdt.kind == WDT_ARMABLE && s) {
        limit = MS(1000) * s;
        last = now;
    }
    return wdt_running();
}
