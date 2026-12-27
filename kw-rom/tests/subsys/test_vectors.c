/* T1: the byte vectors of contract section 10. The ROM must read the example images, write the example information blocks
 * and treat the example requests exactly as printed there. Only for the chip of the examples (contract 9.3).
 * T1에서 규약 10절의 바이트 벡터를 검사한다. ROM은 거기에 적힌 그대로 예제 이미지를 읽고 예제 정보 블록을 쓰며 예제 요청을
 * 처리해야 한다. 예제의 칩에서만 시험한다(규약 9.3). */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"
#include "vectors.h"

/* Any medium that this ROM has.
 * 이 ROM이 지원하는 매체 중 하나다. */
#define MEDIUM (KW_DT_BOOT_NOR ? 3u : (uint32_t)KW_DT_BOOT_EMMC)

static void put_vector(uint32_t medium, uint32_t slot, const uint8_t *hdr, const uint8_t *state, uint32_t state_len,
                       const uint8_t *payload)
{
    uint8_t *p = slot_at(medium, slot);

    memcpy(p, hdr, 128);
    if (state)
        memcpy(p + 0x200, state, state_len);
    memset(p + 0x1000, 0, 512);
    memcpy(p + 0x1000, payload, 16);
}

/* One example image alone on a medium. how 0: it must be refused with that code.
 * 매체에 예제 이미지를 하나만 둔다. how가 0이면 해당 코드로 거부해야 한다. */
static void image(const char *name, uint32_t slot, uint32_t cmd, uint32_t how, uint32_t code)
{
    t_case("%s request %02x", name, cmd);
    if (cmd)
        request(cmd);
    boot();
    if (how)
        expect_start(MEDIUM, slot, how, 0);
    else
        CHECK(run.outcome == GAVE_UP, "it was started");
    expect_reject(slot, how ? 0x01 : code);
}

static void images(void)
{
    uint8_t *p;

    world_new();
    put_vector(MEDIUM, 3, E1_hdr, E1_state, sizeof(E1_state), FW_payload);
    image("E1", 3, 0, 1, 0);
    CHECK(run.table == 0x10000000u, "E1 starts at %08x", run.table);
    image("E1", 3, 0x04, 1, 0);                         /* confirmed: how 1 also when the request names it
                                                         * 확정된 이미지는 요청에서 지정해도 how가 1이다 */

    world_new();
    put_vector(MEDIUM, 1, E2_hdr, 0, 0, BL1_payload);
    image("E2", 1, 0, 3, 0);
    CHECK(run.table == 0x1001C000u, "E2 starts at %08x", run.table);
    image("E2", 1, 0x01, 2, 0);
    put32(slot_at(MEDIUM, 1) + 0x200, 0x4642D909u);     /* "Confirmed, word 0 reads 09 D9 42 46"
                                                         * "확정 상태에서 워드 0을 읽으면 09 D9 42 46이다" */
    image("E2 confirmed", 1, 0, 1, 0);

    world_new();
    put_vector(MEDIUM, 3, E1_hdr, E1_state, sizeof(E1_state), FW_payload);
    p = slot_at(MEDIUM, 3);
    p[0x18] = 0x03;
    image("E3", 3, 0, 0, 0x13);
    CHECK(kw_crc32(p, 124) == 0xCBE71ABFu, "E3: computed header CRC");

    world_new();
    put_vector(MEDIUM, 3, E1_hdr, E1_state, sizeof(E1_state), FW_payload);
    p = slot_at(MEDIUM, 3);
    p[0x100F] = 0x67;
    image("E4", 3, 0, 0, 0x21);
    CHECK(kw_crc32(p + 0x1000, 16) == 0xF9D4FB08u, "E4: computed payload CRC");

    world_new();
    put_vector(MEDIUM, 3, E1_hdr, 0, 0, FW_payload);
    put32(slot_at(MEDIUM, 3) + 0x200, 0x4642D909u);
    image("E5", 3, 0, 3, 0);

    world_new();
    put_vector(MEDIUM, 3, E6_hdr, 0, 0, FW_payload);
    image("E6", 3, 0, 0, 0x17);

    world_new();
    put_vector(MEDIUM, 3, E7_hdr, 0, 0, FW_payload);
    image("E7", 3, 0, 0, 0x18);                         /* that no payload byte was loaded is checked by boot()
                                                         * 페이로드를 한 바이트도 적재하지 않았는지 boot()가 확인한다 */

    world_new();
    put_vector(MEDIUM, 3, E8_hdr, 0, 0, FW_payload);
    image("E8", 3, 0, 0, 0x1A);
#ifdef KW_TEST_ENV
    start.board = 1;                                    /* identity is checked before min_bl1
                                                         * min_bl1보다 식별 정보를 먼저 검사한다 */
    image("E8 on board 1", 3, 0, 0, 0x17);
    start.board = 2;
    image("E8 on board 2", 3, 0, 0, 0x1A);
    world_new();
    put_vector(MEDIUM, 3, E1_hdr, E1_state, sizeof(E1_state), FW_payload);
    start.board = 1;
    image("E1 on board 1", 3, 0, 1, 0);
    start.board = 2;
    image("E1 on board 2", 3, 0, 0, 0x17);
#endif

    world_new();                                        /* the trial word belongs to a BL1: nothing for a ROM
                                                         * 시험 워드는 BL1이 처리한다. ROM이 할 일은 없다 */
    put_vector(MEDIUM, 3, E1_hdr, E9_state, sizeof(E9_state), FW_payload);
    image("E9", 3, 0, 3, 0);
    image("E9", 3, 0x04, 2, 0);
}

static void crc(void)
{
    static const uint8_t zero[124];

    t_case("CRC-32 vectors");
    CHECK(kw_crc32("123456789", 9) == 0xCBF43926u, "\"123456789\"");
    CHECK(kw_crc32("KIMG", 4) == 0xBF755314u, "\"KIMG\"");
    CHECK(kw_crc32(zero, 124) == 0x15D70E0Cu, "124 zero bytes");
    CHECK(kw_crc32(zero, 0) == 0, "no byte");
    CHECK(kw_crc32(E1_hdr, 124) == get32(E1_hdr + 124), "E1");
    CHECK(kw_crc32(I1, 28) == get32(I1 + 28), "I1");
    t_case("I4: one changed byte");
    {
        uint8_t i4[32];

        memcpy(i4, I1, 32);
        i4[0x12 - 4] = 4;
        CHECK(kw_crc32(i4, 28) == 0xF9A2DB79u, "I4");
    }
}

#ifdef KW_TEST_ENV
/* Compares the information block with an example, except the bytes that a BL1 changed afterwards (contract 5.2, "B").
 * 정보 블록을 예제와 비교한다. 이후 BL1이 바꾼 바이트는 제외한다(규약 5.2의 "B"). */
static void info(const uint8_t *want, int bl1_followed)
{
    const uint8_t *got = data_ram + 4;
    uint32_t i, off;

    for (i = 0; i < 32; i++) {
        off = i + 4;
        if (bl1_followed && (off == 15 || off == 18 || off == 19 || off == 22 || off == 23 || off >= 28))
            continue;
        CHECK(got[i] == want[i], "information block, offset %02x: %02x, the contract prints %02x", off, got[i], want[i]);
    }
}

#endif

static void put_version(uint32_t medium, uint32_t slot, uint32_t version, int confirmed, int bad_payload)
{
    struct img i;

    img_init(&i, slot, version);
    i.confirmed = confirmed;
    i.bad_payload = bad_payload;
    img_put(medium, slot, &i);
}

static void information_blocks(void)
{
#ifdef KW_TEST_ENV
#if KW_DT_BOOT_EMMC == 1
    world_new();
    t_case("I1");
    put_version(1, 1, 3, 1, 0);
    put_version(1, 2, 2, 1, 0);
    put_version(1, 3, 9, 1, 0);
    start.reset_reason = 1;
    boot();
    info(I1, 1);

    world_new();
    t_case("I3");
    put_version(1, 1, 3, 1, 0);
    put_version(1, 2, 4, 1, 1);
    start.reset_reason = 3;
    boot();
    info(I3, 1);
#endif
#if KW_DT_BOOT_NOR
    world_new();
    t_case("I2");
    put_version(3, 3, 1, 1, 0);
    put_version(3, 4, 2, 0, 0);
    card.absent = 1;
    memcpy(start.req, R1, 12);
    start.reset_reason = 4;
    wdt.kind = WDT_ARMABLE;
    boot();
    info(I2, 0);
    CHECK(run.arm_s == 10, "the watchdog was armed with %u s, the request says 10", run.arm_s);
    CHECK(!memcmp(data_ram + 36, R1_after, 12), "R1 after the ROM");
#endif
#endif
}

static void requests(void)
{
    world_new();
    put_version(MEDIUM, 3, 1, 1, 0);
    put_version(MEDIUM, 4, 2, 0, 0);
    t_case("R1");
    memcpy(start.req, R1, 12);
    boot();
    expect_start(MEDIUM, 4, 2, 0);
    CHECK(!memcmp(data_ram + 36, R1_after, 12), "R1 after the ROM");

    t_case("R2: wrong check word");
    memcpy(start.req, R2, 12);
    boot();
    expect_start(MEDIUM, 3, 1, 0);
    CHECK(!SHARED->req_magic, "the magic is still there");

    put_version(MEDIUM, 1, 1, 0, 0);
    t_case("R3");
    memcpy(start.req, R3, 12);
    boot();
    expect_start(MEDIUM, 1, 2, 0);
    CHECK(!memcmp(data_ram + 36, R3_after, 12), "R3 after the ROM");

    t_case("R4: recovery");
    memcpy(start.req, R4, 12);
    boot();
    CHECK(run.outcome == GAVE_UP && !strcmp(run.touched, "U"), "only the stream may be tried, not %s", run.touched);

    t_case("R5: recovery with bits of the firmware");
    memcpy(start.req, R5, 12);
    boot();
    CHECK(run.outcome == GAVE_UP && !strcmp(run.touched, "U"), "only the stream may be tried, not %s", run.touched);
    CHECK(!memcmp(data_ram + 36, R5_after, 12), "R5 after the ROM");
}

void test_vectors(void)
{
    crc();
    images();
    information_blocks();
    requests();
}
