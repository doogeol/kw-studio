/* kw-rom, test only: driver of a watchdog with invented registers, class "watchdog". The reference chips have none, because the
 * real IP is unknown: the devicetree overlay beside this file adds the device to whatever chip is under test. It shows that
 * the ROM would serve a watchdog in time, and that a new driver needs its source, its binding and its node, nothing else.
 * Model of the device: class Watchdog of tests/emu/devices.py.
 * kw-rom 테스트 전용으로 가상 레지스터를 쓰는 "watchdog" 클래스 드라이버다. 실제 IP를 알 수 없어 참조 칩에는 watchdog이 없다.
 * 이 파일 옆의 devicetree 오버레이가 테스트 대상 칩에 장치를 추가한다. ROM이 제때 watchdog을 갱신할 수 있으며 새 드라이버에는
 * 소스, 바인딩, 노드만 필요함을 보여 준다. 장치 모델은 tests/emu/devices.py의 Watchdog 클래스다. */
#include <kw/driver.h>
#include <kw/drivers/watchdog.h>

enum { FEED = 0x00, RUN = 0x04 };       /* a write to FEED serves it; a write of n to RUN starts it with n seconds, a read
                                         * says 1 when it runs
                                         * FEED에 쓰면 갱신하고 RUN에 n을 쓰면 n초로 시작한다. 동작 중 RUN을 읽으면 1이다. */

static void test_wdt_feed(const struct kw_device *dev)
{
    const struct test_wdt_cfg *c = dev->cfg;

    wr32(c->base + FEED, 1);
}

static int test_wdt_arm(const struct kw_device *dev, uint32_t s)
{
    const struct test_wdt_cfg *c = dev->cfg;

    if (s)
        wr32(c->base + RUN, s);
    return (int)rd32(c->base + RUN);
}

const struct kw_wdt_ops test_wdt_api = { .feed = test_wdt_feed, .arm = test_wdt_arm };
