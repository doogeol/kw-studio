/* kw-bl1 host tests T15, T16: the guards between a number in a header and the wires of a medium or the RAM. Each lies in another
 * function and has a limit of its own:
 *   R1  hdr_check()                          sizes, load address and entry against the slot and the RAM below BL1
 *   I   examine(), bl1_boot_pair()           the number of the slot, and at most two slots
 *   R2  medium_read()                        the number of the slot, and the blocks of a request against the slot
 *   R3  kw_mmc_read(), kw_flash_read()       first block and block number, each by itself, against the slots on the medium
 *   R4  load()                               the place in RAM and the entry once more, just before RAM is written
 *   W1  medium_mark()                        slot 3 or 4, and one of the four tried words
 *   W2  kw_mmc_write(), kw_flash_program()   a list of the only places that BL1 writes; the eMMC gets the rest of the record as
 *                                            the device holds it, not as the caller has it
 * What gives an address its meaning is guarded as well: the medium that is open and what the driver of the eMMC knows about the
 * device are kept twice, so that a stray write is noticed before a command goes out; what an eMMC says about its addresses is
 * compared with what it does; and a NOR that repeats its contents is found.
 * T15 asks each one directly, because behind a guard that works the next one never sees a bad number: "refused" is the answer and
 * no access to a device. T16 runs whole starts and requests that pass a boundary, and wants no forbidden access (forbidden() in
 * bus.c, called by the storage of mkimg.c); tools.guard_mutants takes guards out of the sources and runs both again.
 *
 * What is right is computed here in 64 bits, where nothing wraps, and not with the functions of BL1.
 * kw-bl1 호스트 테스트 T15와 T16은 헤더의 수치가 매체의 선이나 RAM에 도달하기 전의 보호 검사를 다룬다. 각각 별도 함수에 있고
 * 자체 한도를 쓴다. R1의 hdr_check()는 크기, 적재 주소, 진입점을 slot과 BL1 아래의 RAM 범위에 대조한다. I의 examine()과
 * bl1_boot_pair()는 slot 번호와 최대 두 개라는 제한을 확인한다. R2의 medium_read()는 slot 번호와 요청 블록의 slot 범위를
 * 확인한다. R3의 kw_mmc_read()와 kw_flash_read()는 첫 블록과 블록 번호를 따로 매체의 slot과 대조한다. R4의 load()는 RAM에 쓰기
 * 직전에 RAM 위치와 진입점을 다시 검사한다. W1의 medium_mark()는 slot 3 또는 4인지, 시도 표시 워드 네 개 중 하나인지 검사한다.
 * W2의 kw_mmc_write()와 kw_flash_program()은 BL1이 쓸 수 있는 위치의 목록을 사용한다. eMMC에는 기록의 나머지 부분을 호출자의
 * 값 대신 장치가 보유한 값으로 보낸다. 주소를 해석하는 정보도 보호한다. 열린 매체와 eMMC 드라이버가 파악한 장치 정보를 두 벌씩
 * 보관해 잘못된 쓰기를 명령 전송 전에 잡는다. eMMC가 알린 주소 방식을 실제 동작과 비교하고 내용이 반복되는 NOR도 찾아낸다.
 * 앞의 보호 검사가 동작하면 다음 검사는 잘못된 수를 받을 일이 없으므로 T15는 각각 직접 호출한다. "거부" 응답과 함께 장치
 * 접근이 없어야 한다. T16은 전체 시작 과정과 경계를 넘는 요청을 실행해 금지된 접근이 없는지 확인한다(mkimg.c의 저장장치가
 * 호출하는 bus.c의 forbidden()). tools.guard_mutants는 소스에서 보호 검사를 빼고 두 테스트를 다시 실행한다. 올바른 결과는 BL1
 * 함수와 독립적으로 값이 넘치지 않는 64비트로 계산한다. */
#include "host.h"
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>

uint32_t hdr_check(const struct kw_img_hdr *h);                         /* bl1_image.c: KW_HOST_STATIC
     * bl1_image.c의 KW_HOST_STATIC */
uint32_t load(uint32_t slot, const struct kw_img_hdr *h);
int mark(uint32_t slot, uint32_t hcrc, uint32_t word);
extern uint32_t mmc_state[2];                                           /* mmc_core.c: KW_HOST_STATIC
     * mmc_core.c의 KW_HOST_STATIC */
extern uint32_t medium_is[2];                                           /* bl1_medium.c: the same / bl1_medium.c도 같다. */

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define BASE     ((uint32_t)KW_DT_CODE_RAM_BASE)
#define END      ((uint32_t)KW_BL1_BASE)

static uint8_t buf[0x100000] __attribute__((aligned(4)));               /* more than any request that passes
     * 통과 가능한 모든 요청보다 크다. */

/* ---- numbers at which a check can be wrong: around a limit, around the powers of two, around 2^32 / 512 ----
 * 검사가 틀릴 수 있는 값인 한도 근처, 2의 거듭제곱 근처, 2^32 / 512 근처 */
struct edges { uint32_t v[96], n; };

static void edge(struct edges *e, uint32_t v)
{
    uint32_t i;

    for (i = 0; i < e->n; i++)
        if (e->v[i] == v)
            return;
    if (e->n == COUNT(e->v))
        t_fail("struct edges is too small");
    else
        e->v[e->n++] = v;
}

static void edges_of(struct edges *e, uint32_t limit, uint32_t unit)
{
    static const uint8_t power[] = { 8, 9, 12, 16, 22, 24, 31 };
    static const uint32_t more[] = { 0x7FFFFFFFu, 0xFFFFFFFEu, 0xFFFFFFFFu, 0xFFFFFE00u, 0xFFFFFE01u, 0x7FFFFFu, 0x800000u, 0x800001u };
    uint32_t i;

    e->n = 0;
    for (i = 0; i < 2; i++) {                           /* what lies below 0 becomes a large number: one more of these
                                                         * 0 아래의 값은 큰 수가 되므로 이런 값을 하나 더 넣는다. */
        edge(e, i);
        edge(e, unit + i);
        edge(e, limit + i);
        edge(e, limit - 1 + i);
        edge(e, limit - unit + i);
        edge(e, limit + unit + i);
        edge(e, 0u - unit + i);
        edge(e, 0u - limit + i);
    }
    edge(e, unit - 1);
    for (i = 0; i < COUNT(power); i++) {
        edge(e, (1u << power[i]) - 1);
        edge(e, 1u << power[i]);
        edge(e, (1u << power[i]) + 1);
    }
    for (i = 0; i < COUNT(more); i++)
        edge(e, more[i]);
}

/* ---- what is right ----
 * 올바른 결과 */
static uint64_t blocks64(uint64_t n)
{
    return (n + 511) / 512 * 512;
}

static int ram_right(uint32_t payload, uint32_t sig, uint32_t place)
{
    return place >= BASE && place + blocks64(payload) + blocks64(sig) <= END;
}

static int header_right(uint32_t payload, uint32_t sig, uint32_t place, uint32_t entry)
{
    return payload >= 8 && sig <= 4096 && blocks64(payload) + blocks64(sig) <= 454656u && place % 4 == 0 &&
           ram_right(payload, sig, place) && entry % 4 == 0 && entry >= place && (uint64_t)entry + 8 <= (uint64_t)place + payload;
}

static const uint16_t sigs[] = { 0, 1, 511, 512, 513, 4095, 4096, 4097, 0x8000, 0xFFFF };

/* ---- T15 ----
 * T15 테스트 */
static uint32_t medium, seen;           /* for the parts below; device_accesses() before a call
                                         * 아래 부분에서 쓸 호출 전의 device_accesses() 값 */

/* Whether the result of a call is wrong: it has to be refused, or not. A part ends at its first failure: with a guard taken out
 * the next call may read for minutes.
 * 호출이 거부되어야 하는지와 실제 결과가 다른지 확인한다. 보호 검사를 뺀 경우 다음 호출이 몇 분씩 읽을 수 있어 각 부분은 처음
 * 실패하면 끝낸다. */
static int wrong(int refused, int right, const char *what, uint32_t a, uint32_t b, uint32_t c)
{
    if (refused == right)
        t_fail("%s(%X, %X, %X) %s", what, a, b, c, right ? "failed" : "was not refused");
    else if (refused && device_accesses() != seen)
        t_fail("%s(%X, %X, %X) was refused after %u accesses", what, a, b, c, device_accesses() - seen);
    else
        return 0;
    return 1;
}

static void open_it(void)
{
    if (medium_open(medium))
        t_fail("medium %u does not open", medium);
}

/* Block numbers behind a first block, for a driver whose slots lie in [from, to): at the end of the slots, and those whose sum with
 * the first block wraps to 0, to the beginning and to the last block of the slots, or does so once it is a byte address.
 * slot이 [from, to)에 있는 드라이버에서 첫 블록 뒤에 적용할 블록 번호다. slot 끝에 해당하는 번호와, 첫 블록에 더하면
 * 오버플로로 0이나 slot의 시작 또는 마지막 블록이 되는 번호, 바이트 주소로 바꿀 때 그렇게 되는 번호를 쓴다. */
static void first_blocks(struct edges *b, uint32_t first, uint32_t from, uint32_t to)
{
    const uint32_t v[] = { 0, 1, 7, 8, to - first - 1, to - first, to - first + 1, 0u - first, from - first, to - 1 - first,
                           0x7FFFFFu, 0x800000u - first, 0x80000000u, 0xFFFFFFFFu };
    uint32_t i;

    b->n = 0;
    for (i = 0; i < COUNT(v); i++)
        edge(b, v[i]);
}

/* The value of a tried word of the image in a slot.
 * slot에 있는 이미지의 시도 표시 워드 값 */
static uint32_t tried_value(uint32_t slot)
{
    return le32(slot_ptr(medium, slot) + 124) ^ 0x44495254u;
}

/* R1
 * R1 검사 */
static void ask_header(uint32_t payload, uint32_t sig, uint32_t place, uint32_t entry)
{
    static uint8_t header[128];
    static int built;
    struct kw_img_hdr h;
    uint32_t code, want = header_right(payload, sig, place, entry) ? 0 : 0x18;

    if (!built) {
        struct img im = good_image(1);

        put_image(3, 3, &im);
        memcpy(header, slot_ptr(3, 3), sizeof(header));
        built = 1;
    }
    put32(header + 12, payload);
    put32(header + 16, place);
    put32(header + 20, entry);
    put32(header + 36, sig << 16);
    put32(header + 124, crc(header, 124));
    memcpy(&h, header, sizeof(h));
    code = hdr_check(&h);
    CHECK(code == want, "payload %X, signature %X, load address %X, entry %X: code %02X, expected %02X", payload, sig, place, entry,
          code, want);
}

static void header_part(void)
{
    struct edges size, place, entry;
    uint32_t i, k;

    bl1_chip = KW_DT_CHIP_ID;                           /* bl1_main() sets these / bl1_main()이 이 값들을 설정한다. */
    bl1_rom = 0;
    edges_of(&size, 454656, 512);
    edge(&size, END - BASE);
    edge(&size, END - BASE + 1);
    edges_of(&place, END, 512);
    for (i = 0; i < 8; i++)
        edge(&place, BASE - 4 + i);
    for (i = 0; i < size.n; i++) {
        for (k = 0; k < place.n; k++)
            ask_header(size.v[i], 0, place.v[k], place.v[k]);
        for (k = 0; k < COUNT(sigs); k++)
            ask_header(size.v[i], sigs[k], BASE, BASE);
    }
    edges_of(&entry, BASE + 0x1000 + 1500, 8);
    for (i = 0; i < 8; i++)
        edge(&entry, BASE + 0x1000 - 4 + i);
    for (i = 0; i < entry.n; i++)
        ask_header(1500, 0, BASE + 0x1000, entry.v[i]);
    ask_header(1500, 0, BASE + 0x1002, BASE + 0x1004);  /* the place alone is no multiple of 4 / 위치만 4의 배수가 아니다 */
}

/* R2: every slot number and every pair of first block and number of blocks. What passes has the bytes of the slot.
 * R2에서 모든 slot 번호와 첫 블록 및 블록 수의 모든 조합을 검사한다. 통과하면 해당 slot의 바이트가 있어야 한다. */
static void window_part(void)
{
    static const uint32_t slots[] = { 3, 4, 0, 1, 2, 5, 6, 255, 256, 0x10003, 0x80000003u, 0xFFFFFFFFu };
    struct edges e;
    uint32_t s, i, k, slot, len, blk, n;
    int right, r;

    open_it();
    edges_of(&e, 896, 8);
    for (s = 0; s < COUNT(slots); s++)
        for (i = 0; i < e.n; i++)
            for (k = 0; k < e.n; k++) {
                slot = slots[s];
                blk = e.v[i];
                n = e.v[k];
                len = slot == 0 || slot == 3 || slot == 4 ? 896 : 0;
                right = slot <= 4 && (uint64_t)blk + n <= len;
                if (right && n && (!slot || medium == 4))
                    continue;                                   /* no slot, or a stream without a sender
                                                                 * slot이 없거나 송신자가 없는 스트림 */
                if (right && n > 2 && !(slot == 3 && !blk && n == len))
                    continue;                                   /* one long read is enough / 긴 읽기는 한 번이면 충분하다. */
                seen = device_accesses();
                r = medium_read(slot, blk, n, buf);
                if (wrong(r != 0, right, "medium_read", slot, blk, n))
                    return;
                if (right && n && memcmp(buf, slot_ptr(medium, slot) + 512 * blk, 512 * n)) {
                    t_fail("slot %u, blocks %u + %u: not the bytes of the slot", slot, blk, n);
                    return;
                }
            }
}

static void stream_part(void)
{
    open_it();
    CHECK(medium_read(0, 895, 1, buf) && uart_asked == 1, "block 895 of the stream: %u blocks asked for", uart_asked);
    CHECK(medium_read(0, 896, 1, buf) && uart_asked == 1, "block 896 of the stream: %u blocks asked for", uart_asked);
    stream_open();                                      /* the stream itself, without the layer above it
                                                         * 위 계층을 거치지 않고 스트림 자체를 검사한다 */
    CHECK(stream_read(896, buf) && uart_asked == 1, "stream_read(896): %u blocks asked for", uart_asked);
    CHECK(stream_read(0xFFFFFFFFu, buf) && uart_asked == 1, "stream_read(FFFFFFFF): %u blocks asked for", uart_asked);
}

/* R3 on the eMMC
 * eMMC의 R3 검사 */
static void emmc_part(void)
{
    static const uint32_t areas[] = { 0, 1, 2, 3, 4, 7, 8, 0x48, 255, 256, 0x10001, 0xFFFFFFFFu };
    const uint32_t from = medium == 2 ? 2048 + 256 : 128, to = medium == 2 ? 4096 : 1024;
    struct edges f, b;
    uint32_t a, i, k, area, first, blk, lba, n;
    int right, r;

    open_it();
    edges_of(&f, to, 8);
    for (i = 0; i < 3; i++) {
        edge(&f, from - 1 + i);
        edge(&f, 128 * i);
        edge(&f, 2048 + 128 * i);
        edge(&f, 2048 + 1151 + i);
    }
    for (a = 0; a < COUNT(areas); a++)
        for (i = 0; i < f.n; i++) {
            area = areas[a];
            first = f.v[i];
            first_blocks(&b, first, from, to);
            for (k = 0; k < b.n; k++) {
                blk = b.v[k];
                right = area <= 2 && first >= from && first <= to && (uint64_t)first + blk < to;
                if (right && !area != (medium == 2))
                    continue;                                   /* inside the limits, but no block of a slot
                                                                 * 한도 안에 있지만 slot의 블록이 아니다. */
                seen = device_accesses();
                emmc_seen.asked = 0;
                r = kw_mmc_read(KW_DEV_BOOT_MMC, area, first, blk, buf);
                if (wrong(r != 0, right, "kw_mmc_read", area, first, blk))
                    return;
                if (!right)
                    continue;
                lba = first + blk;
                n = emmc_k.by_byte || lba % 512 ? 1 : 2;        /* two: the block behind it is read first
                                                                 * 뒤 블록을 먼저 읽으므로 두 개다 */
                if (memcmp(buf, slot_ptr(medium, area == 1 || medium == 2 ? 3 : 4) + 512 * (lba - from), 512) || emmc_seen.asked != n ||
                    emmc_seen.ask[n - 1].arg != lba * (emmc_k.by_byte ? 512 : 1) || emmc_seen.ask[n - 1].area != area ||
                    (n == 2 && emmc_seen.ask[0].arg != lba + 1)) {
                    t_fail("area %u, block %u: not the bytes of the block, or another one was read, too", area, lba);
                    return;
                }
            }
        }
}

/* W2 on the eMMC: the list of places, then the offset of the word at the two legal ones.
 * eMMC의 W2 검사다. 먼저 위치 목록을 확인하고 허용된 두 위치에서 워드 오프셋을 확인한다. */
static void emmc_write_part(void)
{
    static const uint32_t areas[] = { 0, 1, 2, 3, 4, 7, 8, 0x48, 255, 256, 0x10001, 0xFFFFFFFFu };
    static const uint32_t offs[] = { 32, 48, 64, 80, 0, 16, 28, 31, 33, 36, 44, 96, 112, 508, 512, 0x80000020u, 0xFFFFFFF0u };
    struct edges e;
    uint32_t a, i, slot, area, lba;
    int right, r;

    open_it();
    memset(buf, 0, 1024);
    edges_of(&e, medium == 2 ? 4096 : 1024, 8);
    for (i = 0; i < 3; i++) {
        edge(&e, 128 + i);
        edge(&e, 256 + i);
        edge(&e, 2048 + i);
        edge(&e, 2048 + 128 + i);
        edge(&e, 2048 + 256 + i);
        edge(&e, 2048 + 1152 + i);
    }
    for (a = 0; a < COUNT(areas); a++)
        for (i = 0; i < e.n; i++) {
            area = areas[a];
            lba = e.v[i];
            right = medium == 2 ? !area && (lba == 2305 || lba == 3201) : (area == 1 || area == 2) && lba == 129;
            put32(buf + 32, tried_value(area == 2 || lba == 3201 ? 4 : 3));
            seen = device_accesses();
            r = kw_mmc_write(KW_DEV_BOOT_MMC, area, lba, buf, 32);
            if (wrong(r != 0, right, "kw_mmc_write", area, lba, 32))
                return;
        }
    for (slot = 3; slot < 5; slot++)
        for (i = 0; i < COUNT(offs); i++) {
            area = medium == 2 ? 0 : slot == 3 ? 1 : 2;
            lba = medium == 1 ? 129 : slot == 3 ? 2305 : 3201;
            memset(buf, 0, 1024);
            if (i < 4)
                put32(buf + offs[i], tried_value(slot));
            seen = device_accesses();
            r = kw_mmc_write(KW_DEV_BOOT_MMC, area, lba, buf, offs[i]);
            if (wrong(r != 0, i < 4, "kw_mmc_write, word", slot, offs[i], 0))
                return;
        }
    CHECK(tried_words(medium, 3) == 4 && tried_words(medium, 4) == 4, "%u and %u tried words", tried_words(medium, 3),
          tried_words(medium, 4));
}

/* W2: whatever the caller's copy of the state record holds, one word of it reaches the device.
 * W2에서 호출자의 상태 기록 복사본에 무엇이 있든 장치에는 그중 한 워드만 전달된다. */
static void fresh_part(void)
{
    static uint8_t was[512];
    uint32_t slot, i, off, k, area, lba, sent;
    const uint8_t *p;

    open_it();
    for (slot = 3; slot < 5; slot++)
        for (i = 0; i < 5; i++) {
            off = i < 4 ? 32 + 16 * i : 32;
            area = medium == 2 ? 0 : slot == 3 ? 1 : 2;
            lba = medium == 1 ? 129 : slot == 3 ? 2305 : 3201;
            p = slot_ptr(medium, slot) + 512;
            memcpy(was, p, 512);
            for (k = 0; k < 512; k++)
                buf[k] = (uint8_t)(k * 37u + i);
            put32(buf + off, tried_value(slot));
            sent = emmc_seen.idx[24] + emmc_seen.idx[25];
            if (i == 4) {                               /* the record cannot be read: nothing is written
                                                         * 기록을 읽을 수 없어 아무것도 쓰지 않는다. */
                emmc_k.bad_reads = 100;
                emmc_k.bad_read_at = emmc_seen.reads + 1;
                emmc_k.bad_read_kind = 1;
                CHECK(kw_mmc_write(KW_DEV_BOOT_MMC, area, lba, buf, off), "slot %u: written without the record", slot);
                CHECK(emmc_seen.idx[24] + emmc_seen.idx[25] == sent && !memcmp(p, was, 512), "slot %u: a write command", slot);
                emmc_k.bad_reads = emmc_k.bad_read_at = 0;
                emmc_k.bad_read_kind = 0;
                continue;
            }
            CHECK(!kw_mmc_write(KW_DEV_BOOT_MMC, area, lba, buf, off), "slot %u, offset %u: failed", slot, off);
            put32(was + off, tried_value(slot));
            CHECK(!memcmp(p, was, 512) && !memcmp(buf, was, 512), "slot %u, offset %u: more than the word was written", slot, off);
        }
}

/* What the device says about its addresses is compared with what it does. Every block whose number is a multiple of 512, a legal
 * byte address, inside the slots.
 * 장치가 알리는 주소 방식과 실제 동작을 대조한다. slot 안에서 유효한 바이트 주소인 512의 배수 번호를 가진 모든 블록을
 * 검사한다. */
static void byte_part(void)                             /* a device that counts sectors and says "byte"
                                                         * 섹터 단위로 세면서 "byte"라고 알리는 장치 */
{
    const uint32_t odd = medium == 2 ? 2305 : 129;
    uint32_t slot, i;

    CHECK(kw_mmc_init(KW_DEV_BOOT_MMC), "it was believed");
    CHECK(emmc_seen.asked == 1 && emmc_seen.ask[0].arg == odd && emmc_seen.ask[0].area == (medium == 1) && emmc_seen.ask[0].data,
          "%u blocks read, the first is %X of area %u", emmc_seen.asked, emmc_seen.ask[0].arg, emmc_seen.ask[0].area);
    for (slot = 3; slot < 5; slot++) {
        emmc_seen.asked = 0;
        CHECK(kw_mmc_read(KW_DEV_BOOT_MMC, medium == 2 ? 0 : slot == 3 ? 1 : 2, medium == 1 ? 128 : slot == 3 ? 2304 : 3200, 0, buf),
              "slot %u was read", slot);
        for (i = 0; i < emmc_seen.asked && i < COUNT(emmc_seen.ask); i++)
            CHECK(emmc_seen.ask[i].arg == odd, "slot %u: CMD17 %X after the device was refused", slot, emmc_seen.ask[i].arg);
    }
}

static void true_byte_part(void)
{
    CHECK(!kw_mmc_init(KW_DEV_BOOT_MMC), "it was refused");
    CHECK(emmc_seen.asked == 1 && emmc_seen.ask[0].arg == (medium == 2 ? 2305 : 129) && !emmc_seen.ask[0].data && emmc_seen.idx[2] == 2,
          "%u blocks asked for, the first %X; %u identifications", emmc_seen.asked, emmc_seen.ask[0].arg, emmc_seen.idx[2]);
}

/* BL1 relies on it that a device with byte addresses refuses a block at an address that is no multiple of 512. One that delivers it
 * cannot be told from one that counts sectors, and is no boot medium.
 * BL1은 바이트 주소 방식 장치가 512의 배수가 아닌 주소의 블록을 거부한다고 가정한다. 그런 블록을 보내는 장치는 섹터 방식
 * 장치와 구별할 수 없어 부팅 매체로 쓸 수 없다. */
static void any_byte_part(void)
{
    CHECK(kw_mmc_init(KW_DEV_BOOT_MMC) && emmc_seen.asked == 1 && emmc_seen.ask[0].data, "it was believed");
}

static void sector_part(void)                           /* a true one, or a device with byte addresses that says "sector"
                                                         * 정상 장치 또는 바이트 주소를 쓰면서 "sector"라고 알리는 장치 */
{
    const uint32_t from = medium == 2 ? 2304 : 128, to = medium == 2 ? 4096 : 1024;
    uint32_t area, lba, i;
    int r;

    CHECK(!kw_mmc_init(KW_DEV_BOOT_MMC), "it was refused");
    for (area = medium == 2 ? 0 : 1; area <= (medium == 2 ? 0u : 2u); area++)
        for (lba = (from + 511) / 512 * 512; lba < to; lba += 512) {
            emmc_seen.asked = 0;
            r = kw_mmc_read(KW_DEV_BOOT_MMC, area, from, lba - from, buf);
            CHECK((r != 0) == emmc_k.by_byte, "area %u, block %u: result %d", area, lba, r);
            CHECK(emmc_seen.asked && emmc_seen.asked <= COUNT(emmc_seen.ask), "%u blocks asked for", emmc_seen.asked);
            for (i = 0; emmc_k.by_byte && i < emmc_seen.asked; i++)
                CHECK(!emmc_seen.ask[i].data, "area %u, block %u: a foreign block came for CMD17 %X", area, lba, emmc_seen.ask[i].arg);
            if (!emmc_k.by_byte)
                CHECK(emmc_seen.asked == 2 && emmc_seen.ask[0].arg == lba + 1 && emmc_seen.ask[1].arg == lba &&
                      !memcmp(buf, slot_ptr(medium, area == 2 ? 4 : 3) + 512 * (lba - from), 512),
                      "area %u, block %u: %u blocks asked for, or the wrong bytes", area, lba, emmc_seen.asked);
        }
}

/* R3 on the NOR
 * NOR의 R3 검사 */
static void nor_read_part(void)
{
    struct edges f, b;
    uint32_t i, k, first, blk;
    int right, r;

    open_it();
    edges_of(&f, 2048, 8);
    edge(&f, 128);
    edge(&f, 1152);
    for (i = 0; i < f.n; i++) {
        first = f.v[i];
        first_blocks(&b, first, 0, 2048);
        for (k = 0; k < b.n; k++) {
            blk = b.v[k];
            right = first <= 2048 && (uint64_t)first + blk < 2048;
            if (right && first + blk < 256)
                continue;                                       /* BL1 has no business in the slots of the ROM
                                                                 * BL1은 ROM의 slot에 접근할 일이 없다. */
            seen = device_accesses();
            buf[512] = 0x5A;
            r = kw_flash_read(KW_DEV_BOOT_FLASH, first, blk, buf);
            if (wrong(r != 0, right, "kw_flash_read", first, blk, 0))
                return;
            if (right && (memcmp(buf, slot_ptr(3, 1) + 512 * (first + blk), 512) || buf[512] != 0x5A)) {
                t_fail("block %u + %u: not the bytes of the flash", first, blk);
                return;
            }
        }
    }
}

/* A NOR that is smaller than the slots shows the header of every slot again, 0x80000 further on. The header goes through the flash,
 * as in examine().
 * slot보다 작은 NOR는 모든 slot의 헤더를 0x80000만큼 뒤에서 다시 보여 준다. examine()에서처럼 헤더를 플래시를 통해 읽는다. */
static uint32_t copied;                                 /* the slot whose header lies at its partner, too; 0 = none
                                                         * 짝이 되는 slot에도 헤더가 나타나는 slot이다. 없으면 0이다. */

static void repeat_part(void)
{
    struct kw_img_hdr h;
    uint32_t slot;
    int r;

    open_it();
    for (slot = 3; slot < 5; slot++) {
        CHECK(!medium_read(slot, 0, 1, bl1_blk), "slot %u cannot be read", slot);
        memcpy(&h, bl1_blk, sizeof(h));
        r = medium_repeats(slot, &h);
        CHECK(r == ((nor_k.size && nor_k.size < 0x100000) || slot == copied), "slot %u: %d", slot, r);
    }
    seen = device_accesses();
    CHECK(medium_repeats(0, &h) && medium_repeats(5, &h) && medium_repeats(0xFFFFFFFFu, &h) && device_accesses() == seen,
          "a slot that does not exist");
    nor_k.spi_dead = 2;
    CHECK(medium_repeats(3, &h) == 1, "a flash that cannot be read");
    nor_k.spi_dead = 0;
}

static void no_repeat_part(void)                        /* anything but a NOR is never asked / NOR 외에는 요청하지 않는다. */
{
    struct kw_img_hdr h;
    uint32_t slot;

    open_it();
    memset(&h, 0, sizeof(h));
    seen = device_accesses();
    for (slot = 0; slot <= 5; slot++)
        CHECK(!medium_repeats(slot, &h) && device_accesses() == seen, "slot %u", slot);
}

static void repeats(void)
{
    static const uint32_t sizes[] = { 0x10000, 0x20000, 0x40000, 0x80000, 0x100000, 0x200000 };
    static uint8_t saved[512];
    struct img im = good_image(5);
    uint32_t i, slot;
    uint8_t *at;

    for (slot = 1; slot < 5; slot++)
        put_image(3, slot, &im);
    for (i = 0; i < COUNT(sizes); i++) {
        t_case("a NOR of %u KiB: is the header there twice?", sizes[i] / 1024);
        nor_k.size = sizes[i];
        rom_block(3, 1, 1, 0);
        run_part(repeat_part);
    }
    nor_k.size = 0;
    for (copied = 3; copied < 5; copied++) {
        t_case("the header of slot %u a second time, on a NOR of full size", copied);
        at = slot_ptr(3, 1) + (storage_offset(3, copied) ^ 0x80000u);
        memcpy(saved, at, 512);
        memcpy(at, slot_ptr(3, copied), 512);
        rom_block(3, 1, 1, 0);
        run_part(repeat_part);
        memcpy(at, saved, 512);
    }
    copied = 0;
    erase_slot(3, 1);
    erase_slot(3, 2);
}

/* I: the slot numbers and the number of slots that the image layer is asked for.
 * I에서 이미지 계층에 요청하는 slot 번호와 slot 개수를 검사한다. */
static const uint32_t no_slot[] = { 1, 2, 5, 255, 0x80000003u, 0xFFFFFFFFu };

static void image_layer(void)                           /* what bl1_main() sets / bl1_main()이 설정하는 값 */
{
    bl1_share = share();
    bl1_chip = KW_DT_CHIP_ID;
    bl1_rom = 1;
    open_it();
}

static void slot_part(void)
{
    uint8_t before[48];
    uint32_t i, code;

    image_layer();
    memcpy(before, data_ram, sizeof(before));
    for (i = 0; i < COUNT(no_slot); i++) {
        seen = device_accesses();
        code = bl1_boot_pair(no_slot[i], 1);
        CHECK(code == KW_RJ_NONE && device_accesses() == seen && !memcmp(before, data_ram, sizeof(before)),
              "slot %X: code %02X, %u accesses, or the shared block changed", no_slot[i], code, device_accesses() - seen);
    }
}

static void pair_part(void)                             /* struct cand c[2]: the sanitizer sees a third one
                                                         * struct cand c[2]에서 세 번째 항목에 접근하면 새니타이저가 감지한다 */
{
    erase_slot(medium, 3);
    erase_slot(medium, 4);
    image_layer();
    CHECK(bl1_boot_pair(3, 3) == KW_RJ_MAGIC, "three slots");
    CHECK(bl1_boot_pair(3, 0xFFFFFFFFu) == KW_RJ_MAGIC, "all slots there are");
}

/* A stray write to the name of the medium that is open: nothing is read from another one, and no trial is recorded there.
 * 열린 매체 이름을 잘못 덮어써도 다른 매체에서 읽거나 그곳에 시험을 기록하지 않는다. */
static void copy_part(void)
{
    static const uint32_t codes[] = { 0, 1, 2, 3, 4, 0x100, 0xFFFFFFFFu };
    uint32_t i, slot, n;

    mmc_state[0] = mmc_state[1] = 0;                    /* as after a reset: no eMMC was identified
                                                         * 리셋 직후처럼 식별된 eMMC가 없다 */
    for (i = 0; i < 64 + COUNT(codes); i++) {
        open_it();
        if (medium != 4 && (medium_read(3 + i % 2, 1, 1, bl1_blk) || memcmp(bl1_blk, slot_ptr(medium, 3 + i % 2) + 512, 512))) {
            t_fail("damage %u: slot %u cannot be read before it", i, 3 + i % 2);
            return;
        }
        if (i < 64)
            medium_is[i / 32] ^= 1u << i % 32;
        else if (codes[i - 64] == medium)
            continue;
        else
            medium_is[0] = codes[i - 64];
        CHECK(!medium_cur(), "damage %u: medium %X", i, medium_cur());
        for (slot = 0; slot < 5; slot++) {
            seen = device_accesses();
            if (wrong(medium_read(slot, 0, 1, buf) != 0, 0, "medium_read, medium damaged", slot, medium_is[0], medium_is[1]))
                return;
        }
        for (slot = 3; slot < 5; slot++) {
            seen = device_accesses();
            put32(bl1_blk + 32, 0x44495254u);
            if (wrong(medium_mark(slot, 32) != 0, 0, "medium_mark, medium damaged", slot, medium_is[0], medium_is[1]) ||
                wrong(mark(slot, 0, 0) != 0, 0, "mark, medium damaged", slot, medium_is[0], medium_is[1]))
                return;
        }
        /* The end of the start: an eMMC still gets its CMD0; a host that was never started, maybe without a clock, is left alone.
         * 부팅을 끝낼 때 eMMC에는 여전히 CMD0을 보낸다. 시작한 적 없는 호스트는 클럭이 없을 수 있어 건드리지 않는다. */
        n = emmc_seen.cmds;
        seen = device_accesses();
        medium_close();
        CHECK(emmc_seen.cmds - n == (medium < 3) && (medium < 3 || device_accesses() == seen),
              "damage %u: %u commands and %u accesses at the end", i, emmc_seen.cmds - n, device_accesses() - seen);
    }
    CHECK(!ev_count(EV_WRITE, 0) && !nor_programs, "something was written");
}

/* W2 on the NOR: every word of the blocks around each state record, every length at one place; the tried words pass.
 * NOR의 W2는 각 상태 기록 주변 블록의 모든 워드와 한 위치에서의 모든 길이를 검사한다. 시도 표시 워드는 통과한다. */
static void nor_write_part(void)
{
    static const uint32_t slot_at[] = { 0, 0x10000, 0x20000, 0x90000, 0x100000, 0x1020000, 0xFFFFFE00u };
    static const uint32_t lens[] = { 0, 1, 2, 3, 5, 8, 16, 256, 512, 0x80000004u, 0xFFFFFFFFu };
    uint32_t s, off, in, k, word;
    int right, r;

    open_it();
    for (s = 0; s < COUNT(slot_at); s++)
        for (in = 0; in < 1536 + 16; in++) {
            off = slot_at[s] + in;
            right = (s == 2 || s == 3) && in >= 512 && (in - 512 == 32 || in - 512 == 48 || in - 512 == 64 || in - 512 == 80);
            word = le32(slot_ptr(3, s == 3 ? 4 : 3) + 124) ^ 0x44495254u;
            for (k = 0; k < COUNT(lens) && right; k++) {
                seen = device_accesses();
                if (wrong(kw_flash_program(KW_DEV_BOOT_FLASH, off, buf, lens[k]) != 0, 0, "kw_flash_program", off, lens[k], 0))
                    return;
            }
            seen = device_accesses();
            put32(buf, word);
            r = kw_flash_program(KW_DEV_BOOT_FLASH, off, buf, 4);
            if (wrong(r != 0, right, "kw_flash_program", off, 4, 0))
                return;
        }
    CHECK(tried_words(3, 3) == 4 && tried_words(3, 4) == 4, "%u and %u tried words", tried_words(3, 3), tried_words(3, 4));
}

/* W1: every slot number and every offset; the tried words of slot 3 and 4 pass.
 * W1은 모든 slot 번호와 오프셋을 검사한다. slot 3과 4의 시도 표시 워드는 통과한다. */
static void mark_part(void)
{
    static const uint32_t slots[] = { 3, 4, 0, 1, 2, 5, 6, 7, 255, 256, 0x10003, 0x80000003u, 0xFFFFFFFFu };
    struct edges e;
    uint32_t s, i, slot, off;
    int right, r;

    open_it();
    edges_of(&e, 512, 4);
    for (i = 0; i <= 112; i += 4)                       /* confirm, trial, the four tried words, and what lies between
                                                         * 확정, 시험, 시도 표시 워드 네 개와 그 사이의 값들 */
        edge(&e, i);
    for (s = 0; s < COUNT(slots); s++)
        for (i = 0; i < e.n; i++) {
            slot = slots[s];
            off = e.v[i];
            right = (slot == 3 || slot == 4) && (off == 32 || off == 48 || off == 64 || off == 80);
            if (right) {
                if (medium_read(slot, 1, 1, bl1_blk)) {
                    t_fail("the state record cannot be read");
                    return;
                }
                put32(bl1_blk + off, le32(slot_ptr(medium, slot) + 124) ^ 0x44495254u);
            }
            seen = device_accesses();
            r = medium_mark(slot, off);
            if (wrong(r != 0, right, "medium_mark", slot, off, 0))
                return;
        }
    CHECK(tried_words(medium, 3) == 4 && tried_words(medium, 4) == 4, "%u and %u tried words", tried_words(medium, 3),
          tried_words(medium, 4));
}

/* R4: load() with headers that hdr_check() would never let through.
 * R4에서 hdr_check()가 통과시키지 않을 헤더로 load()를 호출한다. */
static void ram_part(void)
{
    struct edges size, place, entry;
    struct kw_img_hdr h;
    uint32_t i, k, s, code;
    int right;

    open_it();
    memset(&h, 0, sizeof(h));
    h.payload_crc = 1;                                  /* no load gets as far as the signature hook
                                                         * 어떤 적재도 서명 훅까지 도달하지 않는다. */
    edges_of(&size, END - BASE, 512);
    edges_of(&place, END, 512);
    for (i = 0; i < 3; i++)
        edge(&place, BASE - 4 + 4 * i);
    edge(&place, KW_DT_DATA_RAM_BASE);
    for (i = 0; i < size.n; i++)
        for (k = 0; k < place.n; k++)
            for (s = 0; s < COUNT(sigs); s++) {
                h.payload_size = size.v[i];
                h.load_addr = place.v[k];
                h.sig_size = sigs[s];
                h.entry = h.load_addr;
                right = h.payload_size >= 8 && h.load_addr % 4 == 0 && ram_right(h.payload_size, h.sig_size, h.load_addr);
                if (right && blocks64(h.payload_size) + h.sig_size > 1024 && !(h.load_addr == BASE && h.payload_size == END - BASE))
                    continue;                           /* a few long reads are enough / 긴 읽기 몇 번이면 충분하다 */
                seen = device_accesses();
                code = load(3, &h);
                if (wrong(code == 0x18, right, "load", h.payload_size, h.sig_size, h.load_addr))
                    return;
            }
    h.payload_size = 1500;
    h.sig_size = 0;
    edges_of(&entry, BASE + 0x1000 + 1500, 8);
    for (i = 0; i < 8; i++)
        edge(&entry, BASE + 0x1000 - 4 + i);
    for (i = 0; i < entry.n; i++)
        for (k = 0; k < 4; k++) {                       /* an entry that is a multiple of 4 behind a place that is not, too
                                                         * 4의 배수가 아닌 위치 뒤에 4의 배수인 진입점이 있는 경우도 포함한다 */
            h.load_addr = BASE + 0x1000 + k;
            h.entry = entry.v[i];
            seen = device_accesses();
            code = load(3, &h);
            if (wrong(code == 0x18, header_right(1500, 0, h.load_addr, h.entry), "load, entry", h.load_addr, h.entry, 0))
                return;
        }
}

/* The number of a tried word is an index into bl1_blk before medium_mark() sees it.
 * 시도 표시 워드 번호는 medium_mark()에 전달되기 전에 bl1_blk의 인덱스로 쓰인다. */
static void word_part(void)
{
    struct edges e;
    uint32_t i;

    open_it();
    edges_of(&e, 4, 1);
    for (i = 0; i < e.n; i++) {
        if (e.v[i] < 4)
            continue;                                   /* T4 and T5 mark the four words / T4와 T5가 워드 네 개에 표시한다. */
        seen = device_accesses();
        if (wrong(mark(3, 0, e.v[i]) != 0, 0, "mark", 3, e.v[i], 0))
            return;
    }
}

/* A stray write to what the driver knows about the device: the next read begins again from the controller reset and brings the
 * right block, a write is refused; no address goes out in the wrong unit or to the wrong area.
 * 드라이버가 파악한 장치 정보를 잘못 덮어쓴 경우 다음 읽기는 컨트롤러 리셋부터 다시 시작해 올바른 블록을 가져오고 쓰기는
 * 거부된다. 잘못된 단위나 잘못된 영역으로 주소가 전송되지 않는다. */
static void damage(uint32_t i)
{
    if (i < 64)
        mmc_state[i / 32] ^= 1u << i % 32;
    else
        mmc_state[0] = mmc_state[1] = i == 64 ? 0 : i == 65 ? 0xFFFFFFFFu : i == 66 ? 0x100 : 1;
}

static void state_part(void)
{
    uint32_t i, slot;

    open_it();
    for (i = 0; i < 68; i++) {
        slot = 3 + i % 2;
        if (medium_read(slot, 1, 1, bl1_blk)) {
            t_fail("slot %u cannot be read", slot);
            return;
        }
        damage(i);
        if (medium_read(slot, 0, 1, buf) || memcmp(buf, slot_ptr(medium, slot), 512) || mmc_state[0] != ~mmc_state[1]) {
            t_fail("damage %u: not the bytes of slot %u", i, slot);
            return;
        }
        put32(bl1_blk + 32, le32(buf + 124) ^ 0x44495254u);
        damage(i);
        if (!medium_mark(slot, 32) || emmc_seen.writes) {
            t_fail("damage %u: slot %u was written", i, slot);
            return;
        }
    }
}

static void part(const char *what, void (*fn)(void))
{
    t_case("%s, medium %u, %s addresses", what, medium, emmc_k.by_byte ? "byte" : "sector");
    if (medium < 4)
        put_confirmed_pair(medium);
    rom_block(medium, 1, 1, 0);
    run_part(fn);
}

void t15_guards(void)
{
    medium = 3;
    part("R1, the header", header_part);
    for (medium = 1; medium < 4; medium++) {
        use_medium(medium);
        for (emmc_k.by_byte = 0; emmc_k.by_byte < (medium == 3 ? 1 : 2); emmc_k.by_byte++) {
            part("R2, the slot", window_part);
            part("R3, the end of the slots", medium == 3 ? nor_read_part : emmc_part);
            part("I, the number of the slot", slot_part);
            part("I, two slots", pair_part);
            part("the medium that is open, damaged", copy_part);
            part("R4, the RAM", ram_part);
            part("W1, the word", mark_part);
            part("W1, the index of the word", word_part);
            if (medium == 3)
                continue;
            part("what the driver knows, damaged", state_part);
            part("W2, the list of places", emmc_write_part);
            part("W2, the record of the device", fresh_part);
            part("what the device says, and so it is", emmc_k.by_byte ? true_byte_part : sector_part);
            emmc_k.says_other = 1;
            part("what the device says, and it counts otherwise", emmc_k.by_byte ? sector_part : byte_part);
            emmc_k.says_other = 0;
            emmc_k.misalign_ok = 1;
            if (emmc_k.by_byte)
                part("what the device says, and it delivers a block at any address", any_byte_part);
            emmc_k.misalign_ok = 0;
        }
        emmc_k.by_byte = 0;
        if (medium < 3)
            part("a second header is looked for on a NOR only", no_repeat_part);
    }
    medium = 3;
    part("W2, the list of places", nor_write_part);
    repeats();
    medium = 4;
    t_opt.stream = 1;
    part("the medium that is open, damaged", copy_part);
    part("a second header is looked for on a NOR only", no_repeat_part);
    part("R2, the slot", window_part);
    part("R2, the end of the stream", stream_part);
    t_opt.stream = 0;
    CHECK(run_.out == OUT_BACK, "a part ended early");
}

/* ---- T16 ----
 * T16 테스트 */

/* Requests that begin in the last slot and leave the medium: refused, by whichever guard. Then, for both slots, first blocks so
 * large that a sum or a byte address made of them wraps.
 * 마지막 slot에서 시작해 매체를 벗어나는 요청은 어느 보호 검사에서든 거부되어야 한다. 이어서 두 slot 모두 합이나 바이트 주소가
 * 넘쳐 돌아갈 만큼 큰 첫 블록을 시험한다. */
static void leave_part(void)
{
    static const uint32_t ask[][2] = { { 895, 2 }, { 896, 1 }, { 897, 1 }, { 1024, 1 }, { 0x10000, 1 }, { 0x700000, 1 } };
    uint32_t i, slot;

    open_it();
    for (i = 0; i < COUNT(ask); i++)
        CHECK(medium_read(4, ask[i][0], ask[i][1], buf), "slot 4, blocks %X + %u: not refused", ask[i][0], ask[i][1]);
    for (slot = 3; slot < 5; slot++)
        for (i = 0; i < 10; i++) {
            const uint32_t at = slot == 3 ? 256 : 1152;         /* its first block: NOR, and user area + 2048
                                                                 * 첫 블록은 NOR 기준이며 사용자 영역이면 2048을 더한다. */
            const uint32_t wrap[] = { 0xFFFFFFFFu, 0u - 2048u - at, 0u - at, 0x80000000u, 0x7FFFFFu };

            seen = device_accesses();
            CHECK(medium_read(slot, wrap[i / 2], 1 + i % 2, buf) && device_accesses() == seen, "slot %u, blocks %X + %u: not refused",
                  slot, wrap[i / 2], 1 + i % 2);
        }
}

static void no_slot_part(void)
{
    uint32_t i;

    image_layer();
    for (i = 0; i < COUNT(no_slot); i++)
        CHECK(!bl1_boot_pair(no_slot[i], 1), "slot %X", no_slot[i]);
}

static uint32_t mark_slot, mark_off;

/* Marks beside the tried words, or in the slots of the ROM.
 * 시도 표시 워드 옆이나 ROM의 slot에 쓰는 표시 */
static void mark_beside_part(void)
{
    open_it();
    medium_read(mark_slot > 2 ? mark_slot : 3, 1, 1, bl1_blk);
    if (mark_off < 512)
        bl1_blk[mark_off] ^= 0x10;                      /* so that a write changes something / 쓰기로 값이 실제로 바뀌게 한다. */
    CHECK(medium_mark(mark_slot, mark_off), "slot %u, offset %X: not refused", mark_slot, mark_off);
}

/* One field of the header with a number from the edges.
 * 헤더 필드 하나에 경계 근처의 값을 넣는다. */
static void start_with(uint32_t slot, uint32_t field, uint32_t v)
{
    static const char *const name[] = { "payload_size", "load_addr", "entry", "sig_size" };
    struct img im = good_image(9);
    uint32_t claim;
    uint8_t *p = slot_ptr(medium, slot);
    int right;

    t_case("medium %u, slot %u, %s %X", medium, slot, name[field], v);
    im.load = im.entry = BASE + 0x1000;
    if (field == 1 || field == 2)
        im.entry = v;
    if (field == 1)
        im.load = v;
    claim = field == 0 ? v : im.size;
    if (field == 3)
        im.sig_size = v;
    right = header_right(claim, im.sig_size, im.load, im.entry);
    if (field == 0 && right)
        im.size = v;
    if (im.sig_size > 4096)
        im.sig_size = 4096;
    put_image(medium, slot, &im);
    put32(p + 12, claim);
    if (field == 3)
        put32(p + 36, (le32(p + 36) & 0xFFFFu) | v << 16);
    reseal(p);
    erase_slot(medium, 7 - slot);
    only_slot = slot;
    rom_block(medium, 1, 1, 0);
    run();
    only_slot = 0;
    if (right)
        expect_start(slot, 3);
    else
        CHECK(run_.out == OUT_RESET, "it was not refused: %d", run_.out);
    CHECK(share()->reject[slot - 1] == (right ? 1 : 0x18), "code %02X", share()->reject[slot - 1]);
}

/* Load address beside a multiple of 4, entry on one.
 * 로드 주소는 4의 배수 바로 옆이고 진입점은 4의 배수다. */
static void start_beside(uint32_t slot)
{
    struct img im = good_image(9);

    t_case("medium %u, slot %u, load address beside the entry", medium, slot);
    im.entry = BASE + 0x1004;
    im.load = BASE + 0x1002;
    put_image(medium, slot, &im);
    erase_slot(medium, 7 - slot);
    rom_block(medium, 1, 1, 0);
    run();
    CHECK(run_.out == OUT_RESET && share()->reject[slot - 1] == 0x18, "out %d, code %02X", run_.out, share()->reject[slot - 1]);
}

/* A medium that is not what the board or the device itself says. BL1 asks for no capacity, so nothing it is told can move a
 * limit; what the medium then brings must neither start nor be written.
 * 보드나 장치 자체가 알린 것과 다른 매체다. BL1은 용량을 묻지 않으므로 어떤 응답으로도 한도를 바꿀 수 없다. 이때 매체가 보내는
 * 내용은 시작해서도 쓰여서도 안 된다. */
static void refused_medium(const char *what, uint32_t code3, uint32_t code4)
{
    t_case("medium %u: %s", medium, what);
    rom_block(medium, 1, 1, 0);
    run();
    CHECK(run_.out == OUT_RESET || run_.out == OUT_HANG, "it was not refused: %d", run_.out);     /* OUT_HANG is reported already
         * OUT_HANG은 이미 보고했다. */
    CHECK(!ev_count(EV_WRITE, 0) && !nor_programs, "it was written");
    if (code4)
        CHECK(share()->reject[2] == code3 && share()->reject[3] == code4, "codes %02X %02X", share()->reject[2], share()->reject[3]);
}

static void wrong_medium(void)
{
    struct img im = good_image(9);
    uint32_t size, slot, kind;

    put_trial_pair(medium, 4, 0);                       /* on trial: BL1 would write if it believed the slot
                                                         * 시험 중이므로 BL1이 이 slot을 신뢰하면 쓰게 된다. */
    erase_slot(medium, 3);
    if (medium == 3) {
        im.load = im.entry = BASE;
        im.size = END - BASE;
        put_image(3, 3, &im);
        put_image(3, 2, &im);                           /* what lies in slot 2 is an image of type BL1
                                                         * slot 2에는 BL1 유형의 이미지가 있다. */
        slot_ptr(3, 2)[5] = 1;
        reseal(slot_ptr(3, 2));
        nor_k.size = 0x20000;                           /* slot 3 shows slot 1, which is empty, and slot 4 shows slot 2
                                                         * slot 3에서는 비어 있는 slot 1이 보이고 slot 4에서는 slot 2가 보인다. */
        memset(slot_ptr(3, 1), 0xFF, 0x1000);
        refused_medium("a NOR of 128 KiB repeats its contents", 0x11, 0x14);
        im = good_image(9);
        for (kind = 0; kind < 3; kind++)                /* what the slots of the ROM hold, and the state of the firmware slots
                                                         * ROM의 slot 내용과 펌웨어 slot의 상태 */
            for (size = 0x10000; size <= 0x200000; size *= 2) {
                im.confirmed = kind < 2;
                im.trial = kind == 2;
                for (slot = 1; slot < 5; slot++)
                    put_image(3, slot, &im);
                for (slot = 1; slot < 3 && !kind; slot++) {
                    slot_ptr(3, slot)[5] = 1;           /* type BL1 / BL1 유형 */
                    reseal(slot_ptr(3, slot));
                }
                nor_k.size = size;
                if (size >= 0x100000) {
                    t_case("medium %u: a NOR of %u KiB with an image in every slot, kind %u", medium, size / 1024, kind);
                    rom_block(medium, 1, 1, 0);
                    run();
                    expect_start(3, kind < 2 ? 1 : 2);
                    continue;
                }
                refused_medium(size == 0x10000 ? "a NOR of 64 KiB with an image in every slot" :
                               size == 0x20000 ? "a NOR of 128 KiB with an image in every slot" :
                               size == 0x40000 ? "a NOR of 256 KiB with an image in every slot" :
                               "a NOR of 512 KiB with an image in every slot", 0, 0);
                CHECK(ev_find(0, EV_READ, 0, 8, 0xFFFF) < 0, "a payload was read");
                for (slot = 3; slot < 5; slot++)        /* 0x14: what it shows is the header of a BL1
                                                         * 0x14는 보이는 헤더가 BL1의 헤더라는 뜻이다. */
                    CHECK(share()->reject[slot - 1] == 0x10 || (!kind && share()->reject[slot - 1] == 0x14), "slot %u: code %02X",
                          slot, share()->reject[slot - 1]);
            }
        nor_k.size = 0;
        erase_slot(3, 1);
        erase_slot(3, 2);
        return;
    }
    emmc_k.blocks = medium == 1 ? 128 : 2048 + 1152;
    refused_medium("an eMMC that ends before slot 4", medium == 1 ? 0x10 : 0x11, 0x10);
    emmc_k.blocks = medium == 1 ? 1024 : 4096;          /* the slots fill it: 512 times a block number is behind its end
                                                         * slot들이 매체를 가득 채워 블록 번호에 512를 곱하면 끝을 넘는다. */
    for (size = 0; size < 2; size++) {                  /* then a device of full size, where such a block exists
                                                         * 그다음에는 그런 블록이 존재하는 전체 크기의 장치를 쓴다. */
        emmc_k.says_other = 1;
        refused_medium("sectors, but it says byte addresses", 0, 0);
        emmc_k.by_byte = 1;
        refused_medium("byte addresses, but it says sectors", 0, 0);
        emmc_k.by_byte = emmc_k.says_other = 0;
        emmc_k.blocks = 0;
    }
}

void t16_nothing_through(void)
{
    static const uint32_t beside[][2] = { { 1, 32 }, { 2, 32 }, { 1, 80 }, { 3, 0 }, { 4, 16 }, { 3, 36 }, { 4, 96 }, { 4, 512 } };
    struct edges e;
    uint32_t slot, field, i;

    for (medium = 1; medium < 4; medium++) {
        use_medium(medium);
        only_slot = 4;
        part("requests over the end of the slots", leave_part);
        only_slot = 0;
        part("slots that do not exist", no_slot_part);
        for (i = 0; i < COUNT(beside); i++) {
            mark_slot = beside[i][0];
            mark_off = beside[i][1];
            part("marks beside the tried words", mark_beside_part);
        }
        for (slot = 3; slot < 5; slot++)
            for (field = 0; field < 4; field++) {
                if (field == 0) {
                    edges_of(&e, END - BASE - 0x1000, 512);
                    edge(&e, 454656);
                    edge(&e, 454657);
                } else if (field == 3) {
                    for (e.n = 0; e.n < COUNT(sigs); e.n++)
                        e.v[e.n] = sigs[e.n];
                } else {
                    edges_of(&e, END, 512);
                    edge(&e, BASE);
                    edge(&e, BASE - 4);
                    edge(&e, KW_DT_DATA_RAM_BASE);
                    edge(&e, BASE + 0x1002);            /* inside, and no multiple of 4 / 범위 안이지만 4의 배수는 아니다 */
                }
                for (i = 0; i < e.n; i++)
                    start_with(slot, field, e.v[i]);
            }
        start_beside(3);
        start_beside(4);
        wrong_medium();
    }
}
