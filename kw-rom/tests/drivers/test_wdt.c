/* T10: a watchdog that runs from reset with the shortest period the ROM supports, 50 ms, in every scenario of T4, T6 and
 * T7. The model reports a failure when it fires; boot() compares flag 2 of the information block with the model.
 * T10은 T4, T6, T7의 모든 시나리오에서 ROM이 지원하는 가장 짧은 주기인 50 ms로 리셋부터 watchdog을 동작시킨다. watchdog이
 * 발동하면 모델이 실패를 보고한다. boot()는 정보 블록의 플래그 2를 모델과 대조한다. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"

#ifdef KW_TEST_ENV
#define MEDIUM (KW_DT_BOOT_NOR ? 3u : (uint32_t)KW_DT_BOOT_EMMC)

/* The kick inside CRC and delay, seen directly: the scenarios below use them through the clock of bus.c.
 * CRC와 지연 내부의 watchdog 갱신을 직접 확인한다. 아래 시나리오는 bus.c의 시계를 통해 이를 실행한다. */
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

    wdt_default.kind = WDT_FROM_RESET;                  /* from here on in every world_new()
                                                         * 이후 모든 world_new() 호출에 적용한다 */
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
