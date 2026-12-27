/* T11: the hooks whose presence changes the ROM: rom_sig_check() (contract 2.4) and rom_floor() (contract 4.6). The
 * signature scheme here is a private one for this test, not a real one: 0x8001, length 4, CRC-32 over header bytes 0..123
 * and the payload, XOR a "key". What it proves is that the hook gets the header as it was checked, the payload and the
 * block at the right places, from storage and from the stream.
 * T11에서 검사할 두 훅은 구현 여부에 따라 ROM 동작을 바꾸는 rom_sig_check()(규약 2.4)와 rom_floor()(규약 4.6)다. 여기서는 이
 * 테스트 전용으로 만든 가짜 서명 방식을 쓴다. 방식은 0x8001, 길이는 4다. 헤더의 0..123 바이트와 페이로드에 대해 CRC-32를
 * 계산한 뒤 "키"와 XOR한다. 저장 장치와 스트림에서 각각 읽었을 때 훅이 검사 당시 그대로의 헤더와 페이로드, 서명 블록을 올바른
 * 위치에서 받는지 확인한다. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"

#ifdef KW_TEST_CHECK_HOOKS
#define SCHEME 0x00048001u
#define KEY    0x5EC2E700u

static uint32_t floor_bl1, floor_fw, calls;
static int strict;                      /* 0: every block is accepted, for the other tests of this program
                                         * 0이면 이 프로그램의 다른 테스트를 위해 모든 블록을 허용한다 */
static int need_block;

uint32_t t_floor(uint32_t type)
{
    CHECK(type == 1 || type == 2, "floor of type %u", type);
    return type == 1 ? floor_bl1 : floor_fw;
}

static uint32_t digest(const uint8_t *hdr, const uint8_t *payload, uint32_t size)
{
    return t_crc32(hdr, 124) ^ (t_crc32(payload, size) >> 1) ^ KEY;
}

int t_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
{
    const uint8_t *hdr = (const uint8_t *)h;

    calls++;
    CHECK(t_crc32(hdr, 124) == get32(hdr + 124), "the hook does not get the header that was checked");
    CHECK(payload == host_ram(get32(hdr + 16)), "the payload is not where it was loaded");
    CHECK(sig == payload + (get32(hdr + 12) + 511u) / 512u * 512u, "the block is not behind the padded payload");
    CHECK(t_crc32(payload, get32(hdr + 12)) == get32(hdr + 44), "the hook runs before the payload CRC was checked");
    if (!(get32(hdr + 36) >> 16))
        return need_block;
    return strict && !(get32(sig) == SCHEME && get32(sig + 4) == digest(hdr, payload, get32(hdr + 12)));
}

static void sign(uint8_t *file, const struct img *i)
{
    uint8_t *sig;

    img_build(file, i);
    sig = file + img_len(i) - 512;
    put32(sig, SCHEME);
    put32(sig + 4, digest(file, file + 0x1000, i->size));
}

static void signatures(void)
{
    static uint8_t stream_file[IMG_FILE_MAX];
    static const uint32_t slot_type[] = { 1, 3, 0 };
    struct img i;
    uint32_t n, medium, slot;
    uint8_t *file;

    for (medium = 1; medium <= 4; medium++) {
        if (medium == 2)
            continue;                                   /* this ROM reads the boot areas / 이 ROM은 부트 영역을 읽는다 */
        for (n = 0; n < 2; n++) {
            slot = medium == 4 ? 0 : slot_type[n];
            world_new();
            start.media = medium == 4 ? 3 : medium;
            floor_bl1 = floor_fw = 0;
            need_block = 0;
            img_init(&i, n ? 3 : 1, 1);
            i.sig_size = 8;
            file = medium == 4 ? stream_file : slot_at(medium, slot);
            if (medium == 4) {
                uart.file = file;
                uart.len = img_len(&i);
            }
            t_case("medium %u, type %u: good signature", medium, n + 1);
            sign(file, &i);
            calls = 0;
            boot();                                     /* checks flags 3 and 4 / 플래그 3과 4를 검사한다 */
            expect_start(medium, slot, slot ? 3 : 4, 0);
            CHECK(calls == 1, "the hook was called %u times", calls);

            t_case("medium %u, type %u: one byte of the signature changed", medium, n + 1);
            file[img_len(&i) - 512 + 5] ^= 0x01;
            boot();
            CHECK(run.outcome == GAVE_UP, "it was started");
            if (slot)
                expect_reject(slot, 0x22);
            else
                CHECK(run.answer[run.answer_len - 1] == 0x22, "answer %02x", run.answer[run.answer_len - 1]);

            t_case("medium %u, type %u: another header signed", medium, n + 1);
            sign(file, &i);
            put32(file + 40, 1);                        /* the stamp, with a good header CRC / 헤더 CRC가 올바른 스탬프 */
            put32(file + 124, t_crc32(file, 124));
            boot();
            CHECK(run.outcome == GAVE_UP, "it was started");

            t_case("medium %u, type %u: no block, the hook accepts that", medium, n + 1);
            i.sig_size = 0;
            img_build(file, &i);
            uart.len = img_len(&i);
            boot();
            expect_start(medium, slot, slot ? 3 : 4, 0);

            t_case("medium %u, type %u: no block, the hook refuses that", medium, n + 1);
            need_block = 1;
            boot();
            CHECK(run.outcome == GAVE_UP, "it was started");
        }
    }
    t_case("the copy with the wrong signature is passed over");
    world_new();
    need_block = 1;
    img_init(&i, 3, 1);
    i.sig_size = 8;
    sign(slot_at(3, 3), &i);
    img_init(&i, 4, 2);
    i.sig_size = 8;
    i.confirmed = 1;
    img_put(3, 4, &i);
    boot();
    expect_start(3, 3, 3, 0);
    expect_reject(4, 0x22);
    need_block = 0;
}

static void floors(void)
{
    static const struct { uint32_t slot, bl1, fw, level, code; } f[] = {
        { 3, 0, 0, 0, 0 }, { 3, 9, 4, 4, 0 }, { 3, 0, 4, 3, 0x1B }, { 3, 0, 4, 5, 0 }, { 3, 0, 0x80000000u, 0x7FFFFFFF, 0x1B },
        { 1, 4, 9, 4, 0 }, { 1, 4, 0, 3, 0x1B }, { 1, 4, 0, 0xFFFFFFFFu, 0 } };
    struct img i;
    uint32_t n;

    for (n = 0; n < COUNT(f); n++) {
        t_case("slot %u: level %08x, floor %08x", f[n].slot, f[n].level, f[n].slot == 1 ? f[n].bl1 : f[n].fw);
        world_new();
        start.media = 3;
        start.stream_allowed = 0;
        floor_bl1 = f[n].bl1;
        floor_fw = f[n].fw;
        img_init(&i, f[n].slot, 1);
        i.rollback = f[n].level;
        img_put(3, f[n].slot, &i);
        boot();
        CHECK((run.outcome == STARTED) == !f[n].code, "started: %d", run.outcome == STARTED);
        expect_reject(f[n].slot, f[n].code ? f[n].code : 0x01);
    }
    floor_bl1 = floor_fw = 0;
}
#endif

void test_hooks(void)
{
#ifdef KW_TEST_CHECK_HOOKS
    strict = 1;
    signatures();
    strict = 0;
    floors();
#endif
}
