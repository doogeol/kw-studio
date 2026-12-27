/* T3: every check of contract 2.3 at its edge, and the order of the checks. T9: what a start may write to RAM.
 * T3에서 규약 2.3의 각 검사에 대해 경곗값과 검사 순서를 확인한다. T9에서는 시동 시 RAM에 써도 되는 범위를 확인한다. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"
#include <stdio.h>

#define MEDIUM (KW_DT_BOOT_NOR ? 3u : (uint32_t)KW_DT_BOOT_EMMC)
#define BASE   ((uint32_t)KW_DT_CODE_RAM_BASE)
#define SIZE   ((uint32_t)KW_DT_CODE_RAM_SIZE)
#define BL1_MAX 61440u                  /* slot size - 4096: contract 3 / 규약 3에서 정한 slot 크기 - 4096 */
#define FW_MAX  454656u

static struct img im;
static uint32_t im_slot;

static void good(uint32_t slot)         /* begins a case: an image that passes, to be spoiled by the test
                                         * 테스트를 시작할 때 검사를 통과하는 이미지를 만든다. 테스트에서 이 이미지를
                                         * 손상시킨다 */
{
    im_slot = slot;
    img_init(&im, slot, 5);
}

/* Runs the image alone on the medium. code 0: it must start. Else it must be refused with that code; a code below 0x20
 * also means that nothing was loaded, which boot() checks.
 * 매체에 이 이미지만 두고 실행한다. code가 0이면 반드시 시동해야 한다. 그 외에는 해당 코드로 거부해야 한다. 코드가 0x20
 * 미만이면 아무것도 적재하지 않아야 하며 boot()에서 이를 확인한다. */
static void verdict(uint32_t code, const char *what)
{
    t_case("%s", what);
    world_new();
#ifdef KW_TEST_ENV
    start.media = MEDIUM;
    start.stream_allowed = 0;
#endif
    img_put(MEDIUM, im_slot, &im);
    boot();
    if (code)
        CHECK(run.outcome == GAVE_UP, "it was started");
    else
        expect_start(MEDIUM, im_slot, 3, 0);
    expect_reject(im_slot, code ? code : 0x01);
}

static void at(uint32_t load)
{
    im.load = im.entry = load;
}

static void sizes(void)
{
    good(3); im.size = 0;                                   verdict(0x18, "size 0");
    good(3); im.size = 7;                                   verdict(0x18, "size 7");
    good(3); im.size = 8;                                   verdict(0, "size 8");
    good(3); im.size = 511;                                 verdict(0, "size 511");
    good(3); im.size = 512;                                 verdict(0, "size 512");
    good(3); im.size = 513;                                 verdict(0, "size 513");
    good(1); at(BASE); im.size = BL1_MAX;                   verdict(0, "largest BL1");
    good(1); at(BASE); im.claim = BL1_MAX + 1;              verdict(0x18, "BL1 one byte larger");
    good(1); at(BASE); im.size = BL1_MAX - 512; im.sig_size = 512; verdict(0, "largest BL1, signature included");
    good(1); at(BASE); im.claim = BL1_MAX - 511; im.sig_size = 1;  verdict(0x18, "BL1 and signature one block larger");
    good(1); at(BASE); im.size = BL1_MAX - 4096; im.sig_size = 4096; verdict(0, "largest BL1 with the largest signature");
    good(3); im.sig_size = 1;                               verdict(0, "signature block of 1 byte");
    good(3); im.sig_size = 4096;                            verdict(0, "signature block of 4096");
    good(3); im.sig_size = 4097;                            verdict(0x18, "signature block of 4097");
    if (SIZE >= FW_MAX + 512) {
        good(3); at(BASE); im.size = FW_MAX;                verdict(0, "largest firmware");
        good(3); at(BASE); im.claim = FW_MAX + 1;           verdict(0x18, "firmware one byte larger");
        good(3); at(BASE); im.claim = FW_MAX - 512; im.sig_size = 513; verdict(0x18, "firmware and signature too large");
    }
}

/* Sizes that would wrap in 32 bits.
 * 32비트로 계산하면 오버플로가 나는 크기 */
static void wrapping_sizes(void)
{
    static const uint32_t size[] = { 0xFFFFFFFF, 0xFFFFFE00, 0xFFFFFE01, 0x80000000, 0xFFFFF000 };
    uint32_t n;

    for (n = 0; n < COUNT(size); n++) {
        good(3);
        im.claim = size[n];
        verdict(0x18, "payload_size that wraps");
    }
}

static void window(void)
{
    const uint32_t n = 2048;            /* bytes that the image in good(3) takes when its size is n
                                         * good(3)의 이미지 크기가 n일 때 이미지가 차지하는 바이트 수 */

    good(3); at(BASE);                                      verdict(0, "at the base of code RAM");
    good(3); at(BASE - 4);                                  verdict(0x18, "4 bytes below code RAM");
    good(3); at(BASE - 512);                                verdict(0x18, "a block below code RAM");
    good(3); im.size = n; at(BASE + SIZE - n);              verdict(0, "ends with code RAM");
    good(3); im.size = n - 511; at(BASE + SIZE - n);        verdict(0, "its last block ends with code RAM");
    good(3); im.size = n; at(BASE + SIZE - n + 4);          verdict(0x18, "ends 4 bytes behind code RAM");
    good(3); im.size = n; at(BASE + SIZE - n + 512);        verdict(0x18, "ends a block behind code RAM");
    good(3); im.size = n - 511; at(BASE + SIZE - n + 4);    verdict(0x18, "only its padding ends behind code RAM");
    good(3); im.size = n; im.sig_size = 1; at(BASE + SIZE - n); verdict(0x18, "only its signature ends behind code RAM");
    good(3); im.size = n; im.sig_size = 1; at(BASE + SIZE - n - 512); verdict(0, "its signature ends with code RAM");
    good(3); at(BASE + SIZE);                               verdict(0x18, "directly behind code RAM");
    good(3); at(0xFFFFFE00u);                               verdict(0x18, "load address that wraps");
    good(3); at(0);                                         verdict(0x18, "load address 0");
    good(3); at(KW_DT_DATA_RAM_BASE + 0x1000u);               verdict(0x18, "in data RAM");
    good(3); im.load += 1; im.entry = im.load + 3;          verdict(0x18, "load address + 1");
    good(3); im.load += 2; im.entry = im.load + 2;          verdict(0x18, "load address + 2");
    good(3); im.entry = im.load + im.size - 8;              verdict(0, "entry at size - 8");
    good(3); im.entry = im.load + im.size - 4;              verdict(0x18, "entry at size - 4");
    good(3); im.entry = im.load - 4;                        verdict(0x18, "entry before the payload");
    good(3); im.entry = im.load + 2;                        verdict(0x18, "entry + 2");
    good(3); im.entry = im.load + 1;                        verdict(0x18, "entry + 1");
    good(3); im.entry = 0;                                  verdict(0x18, "entry 0");
}

static void other_fields(void)
{
    uint32_t n;

    good(3); im.magic ^= 1u << 31;                          verdict(0x11, "magic");
    good(3); im.hdr_version = 0;                            verdict(0x12, "hdr_version 0");
    good(3); im.hdr_version = 2;                            verdict(0x12, "hdr_version 2");
    for (n = 0; n < 32; n++) {
        good(3); im.hdr_crc_xor = 1u << n;                  verdict(0x13, "one bit of the header CRC");
    }
    good(3); im.type = 1;                                   verdict(0x14, "BL1 in a firmware slot");
    good(1); im.type = 2;                                   verdict(0x14, "firmware in a BL1 slot");
    good(3); im.type = 0;                                   verdict(0x14, "type 0");
    good(3); im.type = 3;                                   verdict(0x14, "type 3");
    good(3); im.flags_opt = 0xFFFF;                         verdict(0, "optional flags");
    for (n = 0; n < 16; n++) {
        good(3); im.flags_req = (uint16_t)(1u << n);        verdict(0x15, "one required flag");
    }
    for (n = 0; n < 256; n++) {
        good(3); im.cpu = (uint8_t)n;
        verdict(n < 32 && (KW_DT_CPU_ACCEPT >> n & 1u) ? 0 : 0x16, "CPU kinds");
    }
    good(3); im.min_rom = KW_DT_ROM_VERSION;                   verdict(0, "min_rom = this ROM");
    good(3); im.min_rom = KW_DT_ROM_VERSION + 1;               verdict(0x19, "min_rom = the next ROM");
    good(3); im.min_rom = 0xFFFF;                           verdict(0x19, "min_rom 0xFFFF");
    good(3); im.min_bl1 = 1;                                verdict(0x1A, "firmware with min_bl1 1");
    good(3); im.min_bl1 = 0x80000000u;                      verdict(0x1A, "firmware with min_bl1 0x80000000");
    good(1); im.min_bl1 = 1;                                verdict(0, "min_bl1 means nothing in a BL1");
    good(3); im.reserved = 0xFF;                            verdict(0, "reserved bytes are ignored");
    good(3); im.stamp = 0xFFFFFFFFu;                        verdict(0, "stamp is ignored");
    good(3); im.bad_payload = 1;                            verdict(0x21, "payload CRC");
#if !KW_ROM_HAS_FLOOR
    good(3); im.rollback = 0;                               verdict(0, "rollback 0 without a floor");
#endif
}

static void identities(void)
{
    uint32_t n;

    good(3); im.n_ids = 0;                                  verdict(0x17, "n_ids 0");
    for (n = 7; n <= 9; n++) {                              /* the only match is the last entry there is
                                                             * 마지막 항목만 일치한다 */
        good(3); im.ids[0] = 0x4B7Eu; im.ids[7] = KW_DT_CHIP_ID; im.n_ids = (uint8_t)n;
        verdict(n < 8 ? 0x17 : 0, "match in the entry 7");
    }
    good(3); im.ids[0] = 0x4B7Eu; im.n_ids = 255; im.reserved = 0;      /* must not read on behind the table
         * 표 끝을 넘어 계속 읽으면 안 된다 */
    verdict(0x17, "n_ids 255 without a match");
    good(3); im.ids[0] = 0x4B7Eu | (uint32_t)KW_DT_CHIP_ID << 16; verdict(0x17, "the chip id in the place of a board id");
#ifdef KW_TEST_ENV
    {
        static const struct { uint32_t image, rom, code; } board[] = {
            { 0, 0, 0 }, { 0, 1, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 1, 2, 0x17 }, { 2, 1, 0x17 }, { 0xFFFF, 1, 0x17 } };

        for (n = 0; n < COUNT(board); n++) {
            t_case("image for board %u, ROM on board %u", board[n].image, board[n].rom);
            world_new();
            good(3);
            im.ids[0] |= board[n].image << 16;
            img_put(MEDIUM, 3, &im);
            start.board = board[n].rom;
            boot();
            CHECK((run.outcome == STARTED) == !board[n].code, "started: %d", run.outcome == STARTED);
            expect_reject(3, board[n].code ? board[n].code : 0x01);
        }
    }
#endif
}

/* "In this order; the first failure is the slot's reject code": two faults in one header, every pair of checks.
 * "이 순서로 검사하며 처음 실패한 검사의 코드가 그 slot의 거부 코드다." 헤더 하나에 결함 두 개를 넣고 가능한 모든 검사 쌍을
 * 시험한다. */
static void spoil(uint32_t check)
{
    switch (check) {
    case 0x11: im.magic = 0x4D4D494Bu; break;
    case 0x12: im.hdr_version = 9; break;
    case 0x13: im.hdr_crc_xor = 0x100; break;
    case 0x14: im.type = 1; break;
    case 0x15: im.flags_req = 0x8000; break;
    case 0x16: im.cpu = 32; break;
    case 0x17: im.ids[0] = 0x4B7E; break;
    case 0x18: im.entry = im.load + im.size; break;
    case 0x19: im.min_rom = 0xFFFF; break;
    case 0x1A: im.min_bl1 = 1; break;
    default:   im.bad_payload = 1; break;
    }
}

static void check_order(void)
{
    static const uint8_t check[] = { 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x21 };
    char what[40];
    uint32_t a, b;

    for (a = 0; a < COUNT(check); a++)
        for (b = a + 1; b < COUNT(check); b++) {
            good(3);
            spoil(check[a]);
            spoil(check[b]);
            snprintf(what, sizeof(what), "faults %02x and %02x", check[a], check[b]);
            verdict(check[a], what);
        }
}

void test_limits(void)
{
    sizes();
    wrapping_sizes();
    window();
    other_fields();
    identities();
    check_order();
}

/* T9. boot() compares RAM after every scenario of every test. Here are the starts that write in the most
 * places: a refused candidate, the edges of code RAM, padding and signature blocks.
 * T9. 모든 테스트의 각 시나리오가 끝나면 boot()에서 RAM을 비교한다. 여기서는 거부한 후보, 코드 RAM 양 끝, 패딩, 서명 블록 등
 * 쓰기 위치가 가장 다양한 시동 사례를 다룬다. */
void test_ram(void)
{
    uint32_t slot;

    for (slot = 1; slot <= 4; slot++) {
        t_case("slot %u: bad copy loaded first, good copy started, others only looked at", slot);
        world_new();
        for (im_slot = 1; im_slot <= 4; im_slot++) {
            img_init(&im, im_slot, im_slot == slot ? 9 : 1);
            im.confirmed = (im_slot > 2) == (slot > 2);
            im.bad_payload = im_slot == slot;
            img_put(MEDIUM, im_slot, &im);
        }
        boot();
        expect_start(MEDIUM, slot > 2 ? 7 - slot : 3 - slot, 1, 0);
        expect_reject(slot, 0x21);
    }
    good(3); at(BASE); im.size = 1;                         verdict(0x18, "refused: code RAM stays as it was");
    good(3); at(BASE); im.size = 9;                         verdict(0, "one block at the base");
    good(3); im.size = 9; at(BASE + SIZE - 512);            verdict(0, "one block at the end");
    good(3); im.size = 513; im.sig_size = 5;                verdict(0, "signature block behind the padding");
    good(1); at(BASE + SIZE - 0x4000); im.size = 0x4000;    verdict(0, "all of the loader area");
}
