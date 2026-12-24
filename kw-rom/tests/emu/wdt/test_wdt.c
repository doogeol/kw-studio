/* kw-rom, test only: driver of a watchdog with invented registers, class "watchdog". The reference chips have none, because the
 * real IP is unknown: the devicetree overlay beside this file adds the device to whatever chip is under test. It shows that
 * the ROM would serve a watchdog in time, and that a new driver needs its source, its binding and its node, nothing else.
 * Model of the device: class Watchdog of tests/emu/devices.py. */
#include <kw/rom.h>
#include <kw/drivers/watchdog.h>

enum { FEED = 0x00, RUN = 0x04 };       /* a write to FEED serves it; a write of n to RUN starts it with n seconds, a read
                                         * says 1 when it runs */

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
