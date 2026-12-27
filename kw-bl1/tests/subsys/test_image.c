/* kw-bl1 host tests T1, T2, T6: is the right image accepted, chosen and started?
 * kw-bl1 호스트 테스트 T1, T2, T6에서 올바른 이미지를 받아들이고 선택해 시작하는지 확인한다. */
#include <stdio.h>
#include "host.h"
#include "vectors.h"

/* ---- T1: the examples of the contract give the verdicts printed there, blocks byte for byte ----
 * T1은 규약의 예제가 명시된 판정을 내리는지 확인하고 블록을 바이트 단위로 대조한다. */
static void put_vector(uint32_t medium, uint32_t slot, const struct vec_hdr *v)
{
    uint8_t *p = slot_ptr(medium, slot);

    erase_slot(medium, slot);
    memset(p, 0, 128);
    memcpy(p, v->head, sizeof(v->head));
    memcpy(p + 124, v->hdr_crc, 4);
    memset(p + 0x1000, 0, 0x2000);
    memcpy(p + 0x1000, vec_payload, sizeof(vec_payload));
}

/* Information block of a ROM on the chip of the examples (contract 9.3).
 * 예제 칩에 있는 ROM의 정보 블록(규약 9.3) */
static void example_block(uint32_t medium)
{
    rom_block(medium, 1, 1, 0);
    put32(data_ram + 8, 0x4B010001);
    seal_block();
}

/* One vector alone in slot 3, then alone in slot 4, with some bytes changed (4 of the state record, else 1).
 * how = 0: refused with the code.
 * 벡터 하나만 slot 3에 넣고 다음에는 slot 4에만 넣는다. 일부 바이트를 바꾼다(상태 기록은 4바이트, 그 외는 1바이트). how =
 * 0이면 해당 코드로 거부된다. */
static void verdict(const char *name, const struct vec_hdr *v, uint32_t at, const uint8_t *bytes, uint32_t how,
                    uint32_t code)
{
    uint32_t m, slot;

    for (m = 1; m < 4; m++) {
        if (!use_medium(m))
            continue;
        for (slot = 3; slot < 5; slot++) {
            t_case("%s in slot %u, medium %u", name, slot, m);
            erase_slot(m, 7 - slot);
            put_vector(m, slot, v);
            if (bytes)
                memcpy(slot_ptr(m, slot) + at, bytes, at < 128 || at >= 0x1000 ? 1 : 4);
            example_block(m);
            run();
            if (how)
                expect_start(slot, how);
            else
                expect_reset(3);
            CHECK(share()->reject[slot - 1] == (how ? 1 : code), "code %02X, expected %02X", share()->reject[slot - 1],
                  how ? 1 : code);
            CHECK(share()->reject[6 - slot] == 0x11, "the empty slot has code %02X", share()->reject[6 - slot]);
        }
    }
}

static void crc_vectors(void)
{
    static const uint8_t zeros[124];

    t_case("CRC-32");
    CHECK(kw_crc32("123456789", 9) == VEC_CRC_DIGITS && kw_crc32("KIMG", 4) == VEC_CRC_KIMG &&
          kw_crc32(zeros, 124) == VEC_CRC_ZEROS, "CRC-32 of BL1");
    CHECK(crc("123456789", 9) == VEC_CRC_DIGITS && crc("KIMG", 4) == VEC_CRC_KIMG && crc(zeros, 124) == VEC_CRC_ZEROS,
          "CRC-32 of the test itself");
}

#ifndef T_SHIPPED
/* I1 and I3: the block of the ROM goes in, the printed block comes out.
 * I1과 I3에서는 ROM 블록을 넣어 규약에 실린 블록이 나와야 한다. */
static void block_vectors(void)
{
    t_case("I1: both confirmed, clock 48 MHz");
    put_vector(1, 3, &vec_e1);
    memcpy(slot_ptr(1, 3) + 0x200, vec_e1_confirm, 4);
    put_vector(1, 4, &vec_e1);
    rom_block(1, 1, 1, 0);
    memcpy(data_ram + 4, vec_i1, 28);
    data_ram[15] = data_ram[18] = data_ram[19] = data_ram[22] = data_ram[23] = 0;       /* fields BL1 has to fill
         * BL1이 채워야 하는 필드 */
    put32(data_ram + 28, 8000000);
    seal_block();
    t_opt.pll = 1;
    run();
    t_opt.pll = 0;
    expect_start(3, 1);
    CHECK(!memcmp(data_ram + 4, vec_i1, 32), "the block is not I1");

    t_case("I3: slot 4 with a bad header, slot 3 as last resort");
    put_vector(1, 3, &vec_e1);
    put_vector(1, 4, &vec_e1);
    slot_ptr(1, 4)[0x18] = 3;
    rom_block(1, 1, 3, 0);
    memcpy(data_ram + 4, vec_i3, 28);
    data_ram[18] = data_ram[19] = data_ram[22] = data_ram[23] = 0;
    seal_block();
    run();
    expect_start(3, 3);
    CHECK(!memcmp(data_ram + 4, vec_i3, 32), "the block is not I3");
}

static void request_vectors(void)
{
    static const uint8_t taken[12] = { 0x4B, 0x52, 0x51, 0x31, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF };

    t_case("R1 as the ROM leaves it: BL1 takes the seconds");
    put_vector(1, 3, &vec_e1);
    memcpy(slot_ptr(1, 3) + 0x210, vec_e9_trial, 4);
    erase_slot(1, 4);
    example_block(1);
    memcpy(data_ram + 36, vec_r1_after_rom, 12);
    t_opt.wdt_present = 1;
    run();
    t_opt.wdt_present = 0;
    expect_start(3, 2);
    CHECK(wdt_seen.armed_s == 10, "watchdog armed with %u s", wdt_seen.armed_s);
    CHECK(!memcmp(data_ram + 36, taken, 12), "the seconds were not taken out of the request");
}
#endif

static void recovery_vector(void)
{
    uint32_t m;

    for (m = 1; m < 4; m++) {
        if (!use_medium(m))
            continue;
        t_case("R4: nothing to start, medium %u", m);
        erase_slot(m, 3);
        erase_slot(m, 4);
        example_block(m);
        run();
        expect_reset(3);
        CHECK(!memcmp(data_ram + 36, vec_r4, 12), "the request is not R4");
    }
}

void t1_vectors(void)
{
    static const uint8_t e3[1] = { 0x03 }, e4[1] = { 0x67 };

    crc_vectors();
    recovery_vector();
    if (KW_DT_BOARD_ID != 1) {                                     /* the examples were built for board 0x0001
         * 예제는 보드 0x0001용으로 빌드되었다. */
        verdict("E8, board 2, BL1 1", &vec_e8, 0x200, 0, 0, 0x1A);
        verdict("E1, board 2", &vec_e1, 0x200, 0, 0, 0x17);
        return;
    }
    verdict("E1", &vec_e1, 0x200, vec_e1_confirm, 1, 0);
    verdict("E3", &vec_e1, 0x18, e3, 0, 0x13);
    verdict("E4", &vec_e1, 0x100F, e4, 0, 0x21);
    verdict("E5", &vec_e1, 0x200, vec_e5_stale, 3, 0);
    verdict("E6", &vec_e6, 0x200, 0, 0, 0x17);
    verdict("E7", &vec_e7, 0x200, 0, 0, 0x18);
    verdict("E8, board 1", &vec_e8, 0x200, 0, 0, 0x17);
#ifndef T_SHIPPED
    t_opt.board_id = 2;
    verdict("E8, board 2, BL1 1", &vec_e8, 0x200, 0, 0, 0x1A);
    t_opt.version = 2;
    verdict("E8, board 2, BL1 2", &vec_e8, 0x200, 0, 3, 0);
    t_opt.board_id = 0;
    verdict("E8, any board, BL1 2", &vec_e8, 0x200, 0, 3, 0);
    t_opt.version = 1;
    verdict("E8, any board, BL1 1", &vec_e8, 0x200, 0, 0, 0x1A);
    t_opt.board_id = 1;
    {
        uint32_t n;

        for (n = 1; n < 3; n++) {
            t_case("E9, %u trial starts allowed", n);
            use_trials(n);
            use_medium(1);
            put_vector(1, 3, &vec_e1);
            memcpy(slot_ptr(1, 3) + 0x210, vec_e9_trial, 4);
            memcpy(slot_ptr(1, 3) + 0x220, vec_e9_tried, 4);
            erase_slot(1, 4);
            example_block(1);
            run();
            expect_start(3, n == 1 ? 3 : 2);
            CHECK(!memcmp(slot_ptr(1, 3) + 0x230, vec_e9_tried, 4) == (n == 2), "tried[1] of E9");
        }
        use_trials(1);
    }
    block_vectors();
    request_vectors();
#endif
}

/* ---- T2: every pair of slot states against a reference written from contract 4.1 ----
 * T2는 모든 slot 상태 쌍을 규약 4.1로 작성한 참조 구현과 비교한다. */
enum { S_FF, S_00, S_TORN, S_BAD_CONF, S_BAD_TRIAL, S_NEW, S_TRIAL, S_TRIED1, S_TRIED2, S_TRIED3, S_TRIED4, S_CONFIRMED,
       S_ACCEPTED, S_STALE, S_LOST_1, S_LOST_2, S_COUNT };
static const char *const state_name[S_COUNT] = { "0xFF", "0x00", "torn header", "confirmed, bad payload", "trial, bad payload",
    "new", "trial", "tried 1", "tried 2", "tried 3", "tried 4", "confirmed", "confirmed, trial word set", "stale words",
    "tried 2, the first word lost", "tried 3, the second word lost" };

static void put_state(uint32_t medium, uint32_t slot, int state, uint32_t version)
{
    struct img im = good_image(version);
    uint8_t *p = slot_ptr(medium, slot);

    im.confirmed = state == S_CONFIRMED || state == S_ACCEPTED || state == S_BAD_CONF;
    im.trial = state == S_BAD_TRIAL || state == S_ACCEPTED || (state >= S_TRIAL && state <= S_TRIED4);
    im.tried = state >= S_TRIAL && state <= S_TRIED4 ? state - S_TRIAL : 0;
    put_image(medium, slot, &im);
    if (state == S_FF || state == S_00)
        memset(p, state == S_FF ? 0xFF : 0, 1024);
    if (state == S_TORN)
        memset(p + 60, 0xFF, 68);                               /* a page program that was cut / 도중에 끊긴 페이지 프로그램 */
    if (state == S_BAD_CONF || state == S_BAD_TRIAL)
        p[0x1000 + im.size - 1] ^= 1;
    if (state == S_STALE) {                                     /* the record of an image that was here before
                                                                 * 이곳에 전에 있던 이미지의 기록 */
        uint32_t w;

        for (w = 0; w < 6; w++)
            put32(p + 512 + 16 * w, 0x12345678u ^ (w == 0 ? 0x4B4F4B4Fu : w == 1 ? 0x4C495254u : 0x44495254u));
    }
    if (state == S_LOST_1 || state == S_LOST_2) {               /* a word that decayed to 0xFF / 손상되어 0xFF가 된 워드 */
        set_state(p, 0, 1, state == S_LOST_1 ? 2 : 3);
        put32(p + 512 + (state == S_LOST_1 ? 32 : 48), 0xFFFFFFFFu);
    }
    if (medium == 3)
        nor_tool_wrote(storage_offset(3, slot), 0x1000);
}

/* What contract 4.1 says about a pair, from the bytes of the slots alone. The images fit chip and board, so "usable" is
 * magic and header CRC here (T6 has the other checks).
 * slot의 바이트만으로 한 쌍을 규약 4.1에 따라 판정한다. 이미지는 칩과 보드에 맞으므로 여기서는 매직 값과 헤더 CRC로 사용 가능
 * 여부를 정한다. 나머지는 T6에서 검사한다. */
struct verdict {
    uint32_t slot, how, reject[2], marks[2];                    /* slot 0 = nothing starts; marks = tried words written
                                                                 * slot 0이면 아무것도 시작하지 않는다. marks는 기록한 시도
                                                                 * 표시 워드 수다. */
};

static struct verdict contract_4_1(uint32_t medium, uint32_t trials)
{
    struct verdict v = { 0, 0, { 0, 0 }, { 0, 0 } };
    uint32_t cls[2], version[2], hdr_crc, i, n, round;          /* class: 0 unusable, 1 U, 2 C, 3 T
                                                                 * 분류값은 0 사용 불가, 1 U, 2 C, 3 T다. */
    const uint8_t *p;

    for (i = 0; i < 2; i++) {
        p = slot_ptr(medium, 3 + i);
        hdr_crc = le32(p + 124);
        version[i] = le32(p + 24);
        v.reject[i] = le32(p) != 0x474D494Bu ? 0x11 : crc(p, 124) != hdr_crc ? 0x13 : 0x02;
        cls[i] = v.reject[i] == 0x02;
        if (!cls[i])
            continue;
        n = tried_words(medium, 3 + i);                         /* "fewer than N tried words set": all of them count
                                                                 * "설정된 시도 표시 워드가 N개 미만"인지 볼 때 모두 센다. */
        if (le32(p + 512) == (hdr_crc ^ 0x4B4F4B4Fu))
            cls[i] = 2;
        else if (le32(p + 512 + 16) == (hdr_crc ^ 0x4C495254u) && n < trials)
            cls[i] = 3;
    }
    for (round = 0; round < 2; round++) {
        if (!cls[0] && !cls[1])
            break;
        i = cls[1] > cls[0] || (cls[1] == cls[0] && version[1] > version[0]);
        p = slot_ptr(medium, 3 + i);
        v.marks[i] = cls[i] == 3;                               /* before the image is loaded, whatever it is worth
                                                                 * 이미지의 가치와 관계없이 적재 전에 처리한다. */
        if (crc(p + 0x1000, le32(p + 12)) == le32(p + 44)) {
            v.slot = 3 + i;
            v.how = cls[i] == 2 ? 1 : cls[i] == 3 ? 2 : 3;
            v.reject[i] = 0x01;
            break;
        }
        v.reject[i] = 0x21;
        cls[i] = 0;
    }
    return v;
}

void t2_selection(void)
{
    static const uint32_t trials[3] = { 1, 2, 4 };
    static const uint32_t version[7][2] = {
        { 5, 4 }, { 5, 5 }, { 5, 6 },                           /* with every pair of states / 모든 상태 쌍으로 시험한다. */
        { 0x7FFFFFFF, 0x80000000 }, { 0x80000000, 0x7FFFFFFF }, /* with equal states: compared as unsigned numbers
                                                                 * 상태가 같을 때는 부호 없는 수로 비교한다. */
        { 1, 0xFFFFFFFF }, { 0xFFFFFFFF, 1 }
    };
    uint32_t t, m, ver, i, tried[2];
    int a, b;
    struct verdict v;

    for (t = 0; t < 3; t++)
        for (m = 1; m < 4; m++)
            for (a = 0; use_trials(trials[t]) && use_medium(m) && a < S_COUNT; a++)
                for (b = 0; b < S_COUNT; b++)
                    for (ver = 0; ver < (a == b ? 7u : 3u); ver++) {
                        t_case("trials %u, medium %u, slot 3 %s version %X, slot 4 %s version %X", trials[t], m,
                               state_name[a], version[ver][0], state_name[b], version[ver][1]);
                        put_state(m, 3, a, version[ver][0]);
                        put_state(m, 4, b, version[ver][1]);
                        v = contract_4_1(m, trials[t]);
                        for (i = 0; i < 2; i++)
                            tried[i] = tried_words(m, 3 + i);
                        rom_block(m, 1, 1, 0);
                        run_.max_rounds = 1;                    /* one pass: a second one would count further trials
                                                                 * 두 번 돌면 시험 횟수가 더 늘어나므로 한 번만 돈다. */
                        run();
                        if (v.slot)
                            expect_start(v.slot, v.how);
                        else
                            CHECK(run_.out == OUT_ROUNDS, "slot %u started, expected nothing", share()->fw_slot);
                        expect_rejects(v.reject[0], v.reject[1]);
                        for (i = 0; i < 2; i++)
                            CHECK(tried_words(m, 3 + i) == tried[i] + v.marks[i], "slot %u: %u tried words, expected %u",
                                  3 + i, tried_words(m, 3 + i), tried[i] + v.marks[i]);
                        CHECK(ev_count(EV_WRITE, 0) == v.marks[0] + v.marks[1], "%u writes", ev_count(EV_WRITE, 0));
                    }
}

/* ---- T6: every limit of contract 2.3 on both sides ----
 * T6은 규약 2.3의 모든 한도 양쪽을 검사한다. */
struct edit {
    uint32_t off, size, value;                                  /* header field that differs from a good image
                                                                 * 정상 이미지와 다른 헤더 필드 */
};

/* Slot 3 holds a good image with the edits, slot 4 nothing. code 0 = it starts.
 * slot 3에는 정상 이미지에 변경을 적용한 것을 넣고 slot 4는 비워 둔다. 코드가 0이면 시작한다. */
static void limit(const char *what, const struct edit *e, uint32_t n, uint32_t code)
{
    struct img im = good_image(9);
    uint32_t m = KW_DT_BOOT_EMMC ? KW_DT_BOOT_EMMC : 3, i, k;
    uint8_t *p = slot_ptr(m, 3);

    t_case("%s", what);
    put_image(m, 3, &im);
    for (i = 0; i < n; i++)
        for (k = 0; k < e[i].size; k++)
            p[e[i].off + k] = (uint8_t)(e[i].value >> 8 * k);
    if (le32(p + 12) <= 0x6F000u)
        put32(p + 44, crc(p + 0x1000, le32(p + 12)));
    if (!(n && e[n - 1].off == 124))
        reseal(p);
    erase_slot(m, 4);
    run();
    if (code)
        expect_reset(3);
    else
        expect_start(3, 3);
    expect_rejects(code ? code : 1, 0x11);
    CHECK(code == 0 || code >= 0x20 || ev_find(0, EV_READ, 3, 8, 0xFFFF) < 0, "payload read before the header was accepted");
}
#define LIMIT(what, code, ...) do { \
        static const char w_[] = what; const struct edit e_[] = { __VA_ARGS__ }; \
        rom_block(KW_DT_BOOT_EMMC ? KW_DT_BOOT_EMMC : 3, 1, 1, 0); \
        limit(w_, e_, sizeof(e_) / sizeof(e_[0]), code); } while (0)

/* Fields of the header (contract 2.2)
 * 헤더 필드(규약 2.2) */
#define F_HDR_VERSION(v) { 4, 1, v }
#define F_TYPE(v)        { 5, 1, v }
#define F_CPU(v)         { 6, 1, v }
#define F_N_IDS(v)       { 7, 1, v }
#define F_FLAGS_OPT(v)   { 8, 2, v }
#define F_FLAGS_REQ(v)   { 10, 2, v }
#define F_SIZE(v)        { 12, 4, v }
#define F_LOAD(v)        { 16, 4, v }
#define F_ENTRY(v)       { 20, 4, v }
#define F_ROLLBACK(v)    { 28, 4, v }
#define F_MIN_BL1(v)     { 32, 4, v }
#define F_MIN_ROM(v)     { 36, 2, v }
#define F_SIG_SIZE(v)    { 38, 2, v }
#define F_ID(i, c, b)    { 48 + 4 * (i), 4, (uint32_t)(b) << 16 | (c) }

static void header_fields(void)
{
    LIMIT("hdr_version 0", 0x12, F_HDR_VERSION(0));
    LIMIT("hdr_version 2", 0x12, F_HDR_VERSION(2));
    LIMIT("header CRC", 0x13, { 124, 4, 0x12345678 });
    LIMIT("a BL1 image in a firmware slot", 0x14, F_TYPE(1));
    LIMIT("type 3", 0x14, F_TYPE(3));
    LIMIT("an unknown optional feature is ignored", 0, F_FLAGS_OPT(0xFFFF));
    LIMIT("an unknown required feature, bit 0", 0x15, F_FLAGS_REQ(1));
    LIMIT("an unknown required feature, bit 15", 0x15, F_FLAGS_REQ(0x8000));
    LIMIT("a reserved byte is ignored", 0, { 80, 4, 0xFFFFFFFF });
    LIMIT("CPU kind 0", 0x16, F_CPU(0));
    LIMIT("CPU kind of another CPU", 0x16, F_CPU(2));
    LIMIT("CPU kind 33: no shift by more than 31", 0x16, F_CPU(33));
    LIMIT("no identity", 0x17, F_N_IDS(0));
    LIMIT("identity in the second entry, one valid", 0x17, F_ID(0, 0x4B7F, 0), F_ID(1, KW_DT_CHIP_ID, 0));
    LIMIT("identity in the second entry, two valid", 0, F_N_IDS(2), F_ID(0, 0x4B7F, 0), F_ID(1, KW_DT_CHIP_ID, 0));
    LIMIT("identity in the eighth entry", 0, F_N_IDS(8), F_ID(0, 0x4B7F, 0), F_ID(7, KW_DT_CHIP_ID, 0));
    LIMIT("255 entries claimed, none fits", 0x17, F_N_IDS(255), F_ID(0, 0x4B7F, 0));
    LIMIT("another board of this chip", 0x17, F_ID(0, KW_DT_CHIP_ID, 0x7777));
    LIMIT("the right board of another chip", 0x17, F_ID(0, 0x4B7F, KW_DT_BOARD_ID));
    LIMIT("min_rom = ROM version", 0, F_MIN_ROM(1));
    LIMIT("min_rom = ROM version + 1", 0x19, F_MIN_ROM(2));
    LIMIT("min_rom 0x100: both bytes count", 0x19, F_MIN_ROM(0x100));
    LIMIT("min_bl1 = version", 0, F_MIN_BL1(KW_CFG_BL1_VERSION));
    LIMIT("min_bl1 = version + 1", 0x1A, F_MIN_BL1(KW_CFG_BL1_VERSION + 1));
}

/* Sizes, load address and entry against the window [code RAM, BL1).
 * 크기, 적재 주소와 진입점을 [코드 RAM, BL1) 구간과 대조한다. */
static void ranges(void)
{
    const uint32_t base = KW_DT_CODE_RAM_BASE, end = KW_BL1_BASE, room = end - base;

    LIMIT("payload of 7 bytes", 0x18, F_SIZE(7));
    LIMIT("payload of 8 bytes", 0, F_SIZE(8));
    LIMIT("payload of 0 bytes", 0x18, F_SIZE(0));
    LIMIT("payload of 0xFFFFFFFF bytes", 0x18, F_SIZE(0xFFFFFFFF));
    LIMIT("payload of 0xFFFFFE01 bytes: rounding would wrap", 0x18, F_SIZE(0xFFFFFE01));
    LIMIT("payload of a slot and a byte", 0x18, F_SIZE(0x6F001));
    LIMIT("payload up to BL1", 0, F_SIZE(room));
    LIMIT("payload one byte into BL1", 0x18, F_SIZE(room + 1));
    LIMIT("last block padded up to BL1", 0, F_SIZE(room - 511));
    LIMIT("signature block up to BL1", 0, F_SIZE(room - 512), F_SIG_SIZE(1));
    LIMIT("signature block into BL1", 0x18, F_SIZE(room), F_SIG_SIZE(1));
    LIMIT("signature block of 4096 bytes", 0, F_SIG_SIZE(4096));
    LIMIT("signature block of 4097 bytes", 0x18, F_SIG_SIZE(4097));
    LIMIT("load address 512 below BL1, one block", 0, F_SIZE(512), F_LOAD(end - 512), F_ENTRY(end - 512));
    LIMIT("load address 508 below BL1, 500 bytes: the padding counts", 0x18, F_SIZE(500), F_LOAD(end - 508), F_ENTRY(end - 508));
    LIMIT("padding of the signature block into BL1", 0x18, F_SIZE(512), F_SIG_SIZE(500), F_LOAD(end - 1020), F_ENTRY(end - 1020));
    LIMIT("load address at BL1", 0x18, F_SIZE(512), F_LOAD(end), F_ENTRY(end));
    LIMIT("load address 512 behind the start of BL1", 0x18, F_SIZE(512), F_LOAD(end + 512), F_ENTRY(end + 512));
    LIMIT("load address below code RAM", 0x18, F_SIZE(512), F_LOAD(base - 512), F_ENTRY(base - 512));
    LIMIT("load address in data RAM", 0x18, F_SIZE(512), F_LOAD(KW_DT_DATA_RAM_BASE + 512), F_ENTRY(KW_DT_DATA_RAM_BASE + 512));
    LIMIT("load address not a multiple of 4", 0x18, F_LOAD(base + 2), F_ENTRY(base + 4));
    LIMIT("entry not a multiple of 4", 0x18, F_ENTRY(base + 1));
    LIMIT("entry below the payload", 0x18, F_LOAD(base + 1024), F_ENTRY(base + 1020));
    LIMIT("entry: last possible table", 0, F_SIZE(256), F_ENTRY(base + 248));
    LIMIT("entry: table passes the end", 0x18, F_SIZE(256), F_ENTRY(base + 252));
}

/* Two defects at once: the code is that of the check that comes first in contract 2.3.
 * 결함이 두 개면 규약 2.3에서 먼저 나오는 검사의 코드가 나와야 한다. */
static void order_of_checks(void)
{
    static const struct { uint32_t code; struct edit e; } d[] = {
        { 0x11, { 0, 1, 0x4C } }, { 0x12, F_HDR_VERSION(9) }, { 0x13, { 124, 4, 0x12345678 } }, { 0x14, F_TYPE(1) },
        { 0x15, F_FLAGS_REQ(4) }, { 0x16, F_CPU(9) }, { 0x17, F_N_IDS(0) }, { 0x18, F_SIZE(4) }, { 0x19, F_MIN_ROM(9) },
        { 0x1A, F_MIN_BL1(99) }
    };
    const uint32_t n = sizeof(d) / sizeof(d[0]);
    uint32_t i, k;
    char what[64];

    for (i = 0; i < n; i++)
        for (k = i + 1; k < n; k++) {
            int crc_first = d[i].code == 0x13;                  /* limit() wants the edit of the CRC as the last one
                                                                 * limit()은 CRC를 마지막에 수정해야 한다. */
            struct edit e[2] = { d[crc_first ? k : i].e, d[crc_first ? i : k].e };

            snprintf(what, sizeof(what), "defects %02X and %02X at once", d[i].code, d[k].code);
            rom_block(KW_DT_BOOT_EMMC ? KW_DT_BOOT_EMMC : 3, 1, 1, 0);
            limit(what, e, 2, d[i].code);
        }
}

#ifndef T_SHIPPED
static uint32_t hook_len, hook_size;                            /* what t_sig_check() has to find
                                                                 * t_sig_check()가 찾아야 하는 값 */

int t_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
{
    const uint8_t *hdr = (const void *)h;

    sig_calls++;
    if (hook_size) {
        CHECK(le32(hdr + 124) == crc(hdr, 124) && le32(hdr + 12) == hook_len, "the hook got another header");
        CHECK(crc(payload, hook_len) == le32(hdr + 44), "the hook got another payload");
        CHECK(sig == payload + ((hook_len + 511u) & ~511u) && sig[0] == 0x80 && sig[1] == 0x81,
              "signature block not at sig");
    }
    return (int)t_opt.sig_result;
}

static void signature(void)
{
    static const struct { uint32_t required, size, result, code, flag; const char *what; } c[] = {
        { 0, 0, 0, 0, 0, "hook, no block" },        { 0, 100, 0, 0, 0x10, "hook accepts a block" },
        { 0, 100, 1, 0x22, 0, "hook refuses" },     { 0, 0, 1, 0x22, 0, "hook refuses an image without block" },
        { 1, 0, 0, 0x22, 0, "block demanded, none" }, { 1, 100, 0, 0, 0x10, "block demanded and accepted" },
        { 1, 100, 1, 0x22, 0, "block demanded and refused" },
    };
    struct img im = good_image(1);
    uint32_t i;

    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        t_case("signature: %s", c[i].what);
        im.sig_size = c[i].size;
        put_image(1, 3, &im);
        erase_slot(1, 4);
        rom_block(1, 1, 1, 0);
        t_sig_required = c[i].required;
        t_opt.sig_result = c[i].result;
        hook_len = im.size;
        hook_size = c[i].size;
        run();
        hook_size = 0;
        expect_rejects(c[i].code ? c[i].code : 1, 0x11);
        CHECK(sig_calls || (c[i].required && !c[i].size), "the hook did not run");
        if (!c[i].code)
            CHECK(share()->flags == c[i].flag, "flags %02X, expected %02X", share()->flags, c[i].flag);
    }
    opt_default();
}

static void identities(void)
{
    static const uint32_t boards[3] = { 0, 1, 2 };
    static const uint32_t roms[6] = { 0, 1, 2, 3, 0x100, 0x101 };
    uint32_t i, k, r;
    struct edit e;

    for (i = 0; i < 3; i++)                                     /* board id of the build x of the image
                                                                 * 빌드의 보드 ID와 이미지의 보드 ID 조합 */
        for (k = 0; k < 3; k++) {
            t_opt.board_id = boards[i];
            e = (struct edit)F_ID(0, KW_DT_CHIP_ID, boards[k]);
            rom_block(1, 1, 1, 0);
            limit("board id of the build and of the image", &e, 1, !boards[i] || !boards[k] || i == k ? 0 : 0x17);
        }
    opt_default();
    for (i = 0; i < 2; i++) {                                   /* one BL1 for two chips: the ROM says which one
                                                                 * 칩 두 개에 BL1 하나를 쓴다. ROM이 어느 칩인지 알려 준다. */
        e = (struct edit)F_ID(0, i ? 0x4B66 : KW_DT_CHIP_ID, 0);
        rom_block(1, 1, 1, 0);
        put32(data_ram + 8, 0x4B66u << 16 | 1u);
        seal_block();
        limit("chip id from the information block", &e, 1, i ? 0 : 0x17);
    }
    rom_block(1, 1, 1, 0);
    data_ram[33] ^= 1;                                          /* no valid block: the chip id of the build
                                                                 * 유효한 블록이 없으면 빌드의 칩 ID를 쓴다. */
    e = (struct edit)F_ID(0, KW_DT_CHIP_ID, 0);
    limit("chip id of the build", &e, 1, 0);
    for (r = 0; r < 6; r++)                                     /* ROM version 0 = unknown: not compared
                                                                 * ROM 버전 0은 알 수 없다는 뜻이므로 비교하지 않는다. */
        for (k = 0; k < 6; k++) {
            e = (struct edit)F_MIN_ROM(roms[k]);
            rom_block(1, 1, 1, 0);
            put32(data_ram + 8, (uint32_t)KW_DT_CHIP_ID << 16 | roms[r]);
            seal_block();
            limit("min_rom against the ROM version", &e, 1, roms[r] && roms[k] > roms[r] ? 0x19 : 0);
        }
}
#endif

void t6_limits(void)
{
    header_fields();
    ranges();
    order_of_checks();
#ifndef T_SHIPPED
    signature();
    identities();
    t_opt.floor = 5;
    LIMIT("rollback level at the floor", 0, F_ROLLBACK(5));
    LIMIT("rollback level below the floor", 0x1B, F_ROLLBACK(4));
    LIMIT("rollback comes last", 0x1A, F_ROLLBACK(4), F_MIN_BL1(99));
    t_opt.floor = 0;
    t_opt.code_base = 0;                                        /* "address - base" must not count on a base above 0
                                                                 * "주소 - 기준 주소" 계산에서 기준 주소가 0보다 크다고
                                                                 * 가정하면 안 된다. */
    ranges();
    t_opt.code_base = 0x10000000;
#else
    {                                                           /* no hook in the shipped configuration
                                                                 * 배포 설정에는 훅이 없다. */
        uint32_t m = KW_DT_BOOT_EMMC ? KW_DT_BOOT_EMMC : 3;
        struct img im = good_image(1);

        t_case("a signature block without a hook");
        im.sig_size = 100;
        put_image(m, 3, &im);
        erase_slot(m, 4);
        rom_block(m, 1, 1, 0);
        run();
        expect_start(3, 3);
        CHECK(!(share()->flags & 0x10), "flag 4 without a hook");
    }
#endif
}
