/* T10: a watchdog that runs from reset with the shortest period the ROM supports, 50 ms, in every scenario of T4, T6 and
 * T7. The model reports a failure when it fires; boot() compares flag 2 of the information block with the model. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"

#ifdef KW_TEST_ENV
#define MEDIUM (KW_DT_BOOT_NOR ? 3u : (uint32_t)KW_DT_BOOT_EMMC)

/* The kick inside CRC and delay, seen directly: the scenarios below use them through the clock of bus.c. */
static void library(void)
{
    static uint8_t bytes[20000];

    t_case("kw_crc32() serves the watchdog every 4 KiB");
    world_new();
    now = run.kick_gap = 0;
    wdt.kind = WDT_FROM_RESET;
    wdt_reset();
    CHECK(kw_crc32(bytes, sizeof(bytes)) == t_crc32(bytes, sizeof(bytes)), "CRC of %u bytes", (unsigned)sizeof(bytes));
    CHECK(now >= sizeof(bytes) * 25u, "the clock of the harness stood still");
    t_case("kw_delay_ms() serves the watchdog every millisecond");
    kw_delay_ms(200);
}

static void scenarios(void)
{
    static const struct { int kind; uint32_t flags; const char *what; } wd[] = {
        { WDT_ABSENT, 0x01, "none" }, { WDT_ARMABLE, 0x05, "armed by the trial" }, { WDT_FROM_RESET, 0x05, "from reset" } };
    uint32_t n;

    library();
    for (n = 0; n < COUNT(wd); n++) {
        world_new();
        t_case("watchdog %s, start on trial", wd[n].what);
        wdt.kind = wd[n].kind;
        put(MEDIUM, 3, 1, 0);
        request(0x0504);
        boot();
        expect_start(MEDIUM, 3, 2, 0);
        CHECK(SHARED->flags == wd[n].flags, "flags %02x", SHARED->flags);
        CHECK(run.arms == 1 && run.arm_s == 5, "armed %u times, %u s", run.arms, run.arm_s);
    }
    world_new();
    t_case("a watchdog that could be armed stays off without a trial");
    wdt.kind = WDT_ARMABLE;
    put(MEDIUM, 3, 1, 0);
    boot();
    expect_start(MEDIUM, 3, 3, 0);
    CHECK(SHARED->flags == 0, "flags %02x", SHARED->flags);

    wdt_default.kind = WDT_FROM_RESET;                  /* from here on in every world_new() */
    test_paths();
    test_emmc();
    test_nor();
    world_new();
    t_case("largest image: the longest CRC");
    {
        struct img i;

        img_init(&i, 3, 1);
        i.load = i.entry = KW_DT_CODE_RAM_BASE;
        i.size = KW_DT_CODE_RAM_SIZE < 454656u ? KW_DT_CODE_RAM_SIZE : 454656u;
        img_put(MEDIUM, 3, &i);
        boot();
        expect_start(MEDIUM, 3, 3, 0);
        CHECK(run.kick_gap <= MS(20), "%u ms without a service", (unsigned)(run.kick_gap / MS(1)));
    }
    wdt_default.kind = WDT_ABSENT;
}
#endif

void test_watchdog(void)
{
#ifdef KW_TEST_ENV
    scenarios();
#endif
}
