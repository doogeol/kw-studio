/* T4: the ways a start can take. T5: the request in RAM. T8: the order of the media.
 * T4는 부팅 경로, T5는 RAM의 요청, T8은 매체 순서를 검사한다. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"
#include "reference.h"

/* Any medium that this ROM has.
 * 이 ROM이 지원하는 매체 중 하나다. */
#define MEDIUM (KW_DT_BOOT_NOR ? 3u : (uint32_t)KW_DT_BOOT_EMMC)

static void put_bad(uint32_t medium, uint32_t slot, uint32_t version)
{
    struct img i;

    img_init(&i, slot, version);
    i.confirmed = i.bad_payload = 1;
    img_put(medium, slot, &i);
}

static void put_needs_bl1(uint32_t medium, uint32_t slot, uint32_t version)
{
    struct img i;

    img_init(&i, slot, version);
    i.confirmed = 1;
    i.min_bl1 = 1;
    img_put(medium, slot, &i);
}

/* --- T4 ---
 * T4 테스트 */

/* Empty media, and only this one is looked at: the reject codes are those of the medium scanned last.
 * 매체가 비어 있으며 이 매체만 확인한다. 거부 코드는 마지막으로 검사한 매체의 값이다. */
static void only(uint32_t medium)
{
    world_new();
#ifdef KW_TEST_ENV
    start.media = medium;
#else
    (void)medium;
#endif
}

static void code_is(uint32_t slot, uint32_t code)
{
#ifdef KW_TEST_ENV
    expect_reject(slot, code);
#else
    (void)slot;                         /* without env/ another medium was scanned before or after
                                         * env/가 없으면 다른 매체를 앞이나 뒤에서 검사했다 */
    (void)code;
#endif
}

static void storage_paths(uint32_t medium)
{
    only(medium);
    t_case("medium %u: a good BL1 goes before the firmware", medium);
    put(medium, 1, 1, 1);
    put(medium, 3, 9, 1);
    boot();
    expect_start(medium, 1, 1, 0);
    code_is(3, 0x00);

    only(medium);
    t_case("medium %u: no BL1: the firmware directly", medium);
    put(medium, 3, 1, 1);
    put(medium, 4, 2, 1);
    boot();
    expect_start(medium, 4, 1, 0);
    code_is(1, 0x11);
    code_is(3, 0x02);

    only(medium);
    t_case("medium %u: both BL1 have a wrong payload CRC", medium);
    put_bad(medium, 1, 1);
    put_bad(medium, 2, 2);
    put(medium, 3, 1, 1);
    boot();
    expect_start(medium, 3, 1, 0);
    code_is(1, 0x21);
    code_is(2, 0x21);

    only(medium);
    t_case("medium %u: a firmware that needs a BL1 and no BL1", medium);
    put_needs_bl1(medium, 3, 1);
    boot();
    CHECK(run.outcome == GAVE_UP, "it was started");
    code_is(3, 0x1A);

    only(medium);
    t_case("medium %u: the newer firmware needs a BL1, the older one starts", medium);
    put(medium, 3, 1, 0);
    put_needs_bl1(medium, 4, 2);
    boot();
    expect_start(medium, 3, 3, 0);
    code_is(4, 0x1A);
}

/* The recovery request and nobody at the other end of the line: storage again after 10 rounds of at least 2 s.
 * 복구 요청이 있지만 회선 반대쪽에 응답할 대상이 없다. 각 2 s 이상씩 10회 순회한 뒤 저장 매체를 다시 시도한다. */
static void recovery_request(void)
{
#if KW_DT_BOOT_STREAM
    world_new();
    t_case("recovery request, silent UART");
    put(MEDIUM, 3, 1, 1);
    request(0x10);
    start.max_rounds = 20;
    boot();
    expect_start(MEDIUM, 3, 1, 10);
    CHECK(run.touched[0] == 'U', "the first device was %c", run.touched[0]);
    CHECK(run.touch_time[1] >= MS(20000), "storage again after %u ms", (unsigned)(run.touch_time[1] / MS(1)));
#endif
    if (KW_DT_BOOT_EMMC && KW_DT_BOOT_NOR && KW_DT_BOOT_STREAM) {
        world_new();
        t_case("nothing to start anywhere: every device, again and again");
        start.max_rounds = 3;
        boot();
        CHECK(run.outcome == GAVE_UP && !strcmp(run.touched, "ENUENUENU"), "devices %s", run.touched);
    }
}

/* A ROM without a stream cannot serve a request for it: flag 1 (checked by boot()) and the normal start.
 * 스트림이 없는 ROM은 스트림 요청을 처리할 수 없다. 플래그 1을 설정하고(boot()에서 확인) 정상 부팅한다. */
static void no_stream(void)
{
#ifdef KW_TEST_ENV
    int strap;

    for (strap = 0; strap < 2; strap++) {
        world_new();
        t_case("no stream in this ROM, asked for by %s", strap ? "strap" : "request");
        put(MEDIUM, 3, 1, 1);
        start.stream_allowed = 0;
        start.strap_rounds = strap;
        if (!strap)
            request(0x10);
        boot();
        expect_start(MEDIUM, 3, 1, 0);
        CHECK(!strchr(run.touched, 'U'), "the UART was used: %s", run.touched);
    }
#endif
}

static void fault(void)
{
    t_case("exception in the ROM");
    world_new();
    start.max_rounds = 2;
    CHECK(boot_fault() == RESET_ASKED && run.rounds == 1, "failure signal %u times, outcome %d", run.rounds, run.outcome);
}

void test_paths(void)
{
    if (KW_DT_BOOT_EMMC)
        storage_paths(KW_DT_BOOT_EMMC);
    if (KW_DT_BOOT_NOR)
        storage_paths(3);
#if KW_DT_BOOT_STREAM
    stream_cases();
#endif
    recovery_request();
    no_stream();
    fault();
}

/* --- T5 ---
 * T5 테스트 */

/* Every slot filled with an unconfirmed image, so that whatever the request names becomes visible.
 * 요청이 어떤 slot을 지정해도 드러나도록 모든 slot을 미확정 이미지로 채운다. */
static void all_unconfirmed(struct ref_slot want[5])
{
    uint32_t s;

    world_new();
#ifdef KW_TEST_ENV
    start.media = MEDIUM;
#endif
    for (s = 1; s <= 4; s++) {
        put(MEDIUM, s, 10 - s, 0);
        want[s] = (struct ref_slot){ .version = 10 - s };
    }
}

/* Checks what the ROM left of a valid request: contract 5.3. That bits 7:0 were gone before the first access to a device
 * and that flag 0 tells of them is checked by boot().
 * 유효한 요청에서 ROM이 남긴 내용을 검사한다(규약 5.3). 첫 장치 접근 전에 비트 7:0이 지워졌고 플래그 0이 이를 알리는지는
 * boot()가 확인한다. */
static void left_over(uint32_t cmd)
{
    CHECK(SHARED->req_magic == 0x3151524Bu && SHARED->req_cmd == (cmd & 0xFFFFFF00u) && SHARED->req_check == ~SHARED->req_cmd,
          "%08x became %08x %08x %08x", cmd, SHARED->req_magic, SHARED->req_cmd, SHARED->req_check);
}

static void every_command(void)
{
    static const uint32_t high[] = { 0x00000000, 0x00000A00, 0xABCD0000, 0xFFFFFF00 };
    struct ref_slot want[5] = { 0 };
    struct ref_result r;
    uint32_t low, h, cmd;

    all_unconfirmed(want);
    wdt.kind = WDT_ARMABLE;
    for (h = 0; h < COUNT(high); h++)
        for (low = 0; low < 256; low++) {
            if (low & 0x10u)                            /* recovery: below / 복구는 아래에서 검사한다 */
                continue;
            cmd = high[h] | low;
            r = ref_select(want, cmd);
            t_case("request %08x", cmd);
            request(cmd);
            boot();
            expect_start(MEDIUM, r.slot, r.how, 0);
            left_over(cmd);
#ifdef KW_TEST_ENV
            CHECK(run.arms == 1 && run.arm_s == (r.how == 2 ? cmd >> 8 & 0xFFu : 0), "how %u: kw_wdt_arm() got %u s",
                  r.how, run.arm_s);
#endif
        }
}

static void invalid_requests(void)
{
    struct ref_slot want[5] = { 0 };
    uint32_t bit;

    all_unconfirmed(want);
    for (bit = 0; bit < 96; bit++) {                    /* one wrong bit in magic, cmd or check
                                                         * magic, cmd 또는 check에 틀린 비트 하나 */
        t_case("request 0A02 with bit %u of its 96 wrong", bit);
        request(0x0A02);
        start.req[bit / 32] ^= 1u << bit % 32;
        boot();
        expect_start(MEDIUM, 1, 3, 0);
        CHECK(!SHARED->req_magic, "the magic is still there");
    }
    t_case("no request: RAM after a power-on");
    start.req[0] = start.req[1] = start.req[2] = 0xA5A5A5A5u;
    boot();
    expect_start(MEDIUM, 1, 3, 0);
}

/* The seconds of a request belong to a start on trial only.
 * 요청의 초 단위 시간은 시험 부팅에만 적용된다. */
static void seconds(void)
{
    world_new();
    put(MEDIUM, 3, 1, 1);
    put(MEDIUM, 4, 2, 0);
    wdt.kind = WDT_ARMABLE;
    t_case("the request names a confirmed slot");
    request(0x3C04);
    boot();
    expect_start(MEDIUM, 3, 1, 0);
    CHECK(run.arm_s == 0, "the watchdog was armed with %u s", run.arm_s);

    t_case("seconds alone");
    request(0x3C00);
    boot();
    expect_start(MEDIUM, 3, 1, 0);
    CHECK(run.arm_s == 0 && SHARED->flags == 0, "armed with %u s, flags %02x", run.arm_s, SHARED->flags);

    t_case("the requested image is damaged: the confirmed one starts without a watchdog");
    put_bad(MEDIUM, 4, 2);
    request(0x3C08);
    boot();
    expect_start(MEDIUM, 3, 1, 0);
    CHECK(run.arm_s == 0, "the watchdog was armed with %u s", run.arm_s);
}

static void recovery(void)
{
#if KW_DT_BOOT_STREAM
    static uint8_t file[IMG_FILE_MAX];
    struct ref_slot want[5] = { 0 };
    struct img i;

    all_unconfirmed(want);
    img_init(&i, 0, 77);
    uart.len = img_len(&i);
    img_build(file, &i);
    uart.file = file;
    t_case("recovery beside other bits: the stream, storage is not touched");
    request(0x12340A1F);
    boot();
    expect_start(4, 0, 4, 0);
    CHECK(!strcmp(run.touched, "U"), "devices %s", run.touched);
    left_over(0x12340A1F);
#endif
}

void test_request(void)
{
    every_command();
    invalid_requests();
    seconds();
    recovery();
}

/* --- T8 ---
 * T8 테스트 */

#if defined(KW_TEST_ENV) && KW_DT_BOOT_NOR && KW_DT_BOOT_STREAM
static void devices(const char *want)
{
    CHECK(!strcmp(run.touched, want), "devices in the order %s, expected %s", run.touched, want);
}

static void order(void)
{
    uint32_t e = KW_DT_BOOT_EMMC;

#if KW_DT_BOOT_EMMC
    world_new();
    put(e, 3, 1, 1);
    put(3, 3, 2, 1);
    t_case("eMMC, then NOR: the eMMC image although the other one is newer");
    start.media = e | 3u << 8;
    boot();
    expect_start(e, 3, 1, 0);
    devices("E");
    t_case("NOR, then eMMC");
    start.media = 3u | e << 8;
    boot();
    expect_start(3, 3, 1, 0);
    devices("N");
    world_new();
    put_bad(e, 3, 1);
    put_bad(e, 4, 2);
    put(3, 1, 1, 1);
    put(3, 3, 1, 1);
    t_case("a BL1 of the second medium: the reject codes tell nothing about the first one");
    start.media = e | 3u << 8;
    boot();
    expect_start(3, 1, 1, 0);
    expect_reject(1, 0x01);
    expect_reject(2, 0x11);
    expect_reject(3, 0x00);
    expect_reject(4, 0x00);
    world_new();
    put(e, 3, 1, 1);
    put(3, 3, 2, 1);
    t_case("NOR only");
    start.media = 3;
    boot();
    expect_start(3, 3, 1, 0);

    world_new();
    put(3, 3, 1, 0);
    t_case("an unconfirmed image of the first medium goes before a confirmed one of the second");
    put(e, 3, 1, 0);
    put(3, 3, 1, 1);
    start.media = e | 3u << 8;
    boot();
    expect_start(e, 3, 3, 0);

    world_new();
    put(3, 4, 1, 1);
    t_case("nothing on the first medium");
    start.media = e | 3u << 8;
    boot();
    expect_start(3, 4, 1, 0);
    devices("EN");
#endif
    world_new();
    put(3, 3, 1, 1);
    t_case("no storage medium named: the stream only");
    start.media = 0;
    boot();
    CHECK(run.outcome == GAVE_UP, "something started");
    devices("U");

    t_case("a medium this ROM does not have is passed over");
    start.media = (e == 1 ? 2u : 1u) | 3u << 8;
    boot();
    expect_start(3, 3, 1, 0);
    devices("N");

    t_case("strap set, then released after 3 rounds");
    start.strap_rounds = 3;
    start.max_rounds = 9;
    boot();
    expect_start(3, 3, 1, 3);
    devices("UN");

    t_case("a strap holds storage off for as long as it is set");
    start.strap_rounds = 100;
    start.max_rounds = 15;
    boot();
    CHECK(run.outcome == GAVE_UP, "something started");
    devices("U");
}
#endif

void test_order(void)
{
#if defined(KW_TEST_ENV) && KW_DT_BOOT_NOR && KW_DT_BOOT_STREAM
    order();
#endif
}
