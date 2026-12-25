/* kw-bl1 host tests T15, T16: the guards between a number in a header and the wires of a medium or the RAM. Each lies in another
 * function and has a limit of its own:
 *   R1  hdr_check()                          sizes, load address and entry against the slot and the RAM below BL1
 *   R2  medium_read()                        the blocks of a request against the slot
 *   R3  kw_mmc_read(), kw_flash_read()       the address against the end of the slots on the medium
 *   R4  load()                               the place in RAM and the entry once more, just before RAM is written
 *   W1  medium_mark()                        slot 3 or 4, and one of the four tried words
 *   W2  kw_mmc_write(), kw_flash_program()   a list of the only places that BL1 writes
 * The driver of the eMMC keeps what it knows about the device twice: a stray write to it is noticed before a command goes out.
 * T15 asks each one directly, because behind a guard that works the next one never sees a bad number: "refused" is the answer and
 * no access to a device. T16 runs whole starts and requests that pass a boundary, and wants no forbidden access (forbidden() in
 * bus.c, called by the storage of mkimg.c); tools.guard_mutants takes guards out of the sources and runs both again.
 *
 * What is right is computed here in 64 bits, where nothing wraps, and not with the functions of BL1. */
#include "host.h"
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>

uint32_t hdr_check(const struct kw_img_hdr *h);                         /* bl1_image.c: KW_HOST_STATIC */
uint32_t load(uint32_t slot, const struct kw_img_hdr *h);
int mark(uint32_t slot, uint32_t hcrc, uint32_t word);
extern uint32_t mmc_state[2];                                           /* mmc_core.c: KW_HOST_STATIC */

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define BASE     ((uint32_t)KW_DT_CODE_RAM_BASE)
#define END      ((uint32_t)KW_BL1_BASE)

static uint8_t buf[0x100000] __attribute__((aligned(4)));               /* more than any request that passes */

/* ---- numbers at which a check can be wrong: around a limit, around the powers of two, around 2^32 / 512 ---- */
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
    for (i = 0; i < 2; i++) {                           /* what lies below 0 becomes a large number: one more of these */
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

/* ---- what is right ---- */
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

/* ---- T15 ---- */
static uint32_t medium, seen;           /* for the parts below; device_accesses() before a call */

/* Whether the result of a call is wrong: it has to be refused, or not. A part ends at its first failure: with a guard taken out
 * the next call may read for minutes. */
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

/* R1 */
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

    bl1_chip = KW_DT_CHIP_ID;                           /* bl1_main() sets these */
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
    ask_header(1500, 0, BASE + 0x1002, BASE + 0x1004);  /* the place alone is no multiple of 4 */
}

/* R2: every slot number and every pair of first block and number of blocks. What passes has the bytes of the slot. */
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
                    continue;                                   /* no slot, or a stream without a sender */
                if (right && n > 2 && !(slot == 3 && !blk && n == len))
                    continue;                                   /* one long read is enough */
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
}

/* R3 and W2 on the eMMC. What passes: every block of a firmware slot; a state record, written as it is. */
static void emmc_part(void)
{
    static const uint32_t areas[] = { 0, 1, 2, 3, 4, 7, 8, 0x48, 255, 256, 0x10001, 0xFFFFFFFFu };
    const uint32_t from = medium == 2 ? 2048 + 256 : 128, to = medium == 2 ? 4096 : 1024;
    struct edges e;
    uint32_t a, i, area, lba;
    int right, r;

    open_it();
    edges_of(&e, to, 8);
    for (i = 0; i < 3; i++) {
        edge(&e, i);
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
            right = area <= 2 && lba < to;
            if (!right || (lba >= from && !area == (medium == 2))) {    /* else inside the limit, but no block of a slot */
                seen = device_accesses();
                r = kw_mmc_read(KW_DEV_BOOT_MMC, area, lba, buf);
                if (wrong(r != 0, right, "kw_mmc_read", area, lba, 0))
                    return;
            }
            right = medium == 2 ? !area && (lba == 2305 || lba == 3201) : (area == 1 || area == 2) && lba == 129;
            seen = device_accesses();
            r = kw_mmc_write(KW_DEV_BOOT_MMC, area, lba, buf);          /* what was read there just now */
            if (wrong(r != 0, right, "kw_mmc_write", area, lba, 0))
                return;
        }
}

/* R3 on the NOR */
static void nor_read_part(void)
{
    struct edges e;
    uint32_t i, k, off, len;
    int right, r;

    open_it();
    edges_of(&e, 0x100000, 512);
    for (i = 0; i < e.n; i++)
        for (k = 0; k < e.n; k++) {
            off = e.v[i];
            len = e.v[k];
            right = (uint64_t)off + len <= 0x100000;
            if (right && (len > 513 || !len || off < 0x20000))
                continue;                                       /* BL1 has no business in the slots of the ROM */
            seen = device_accesses();
            r = kw_flash_read(KW_DEV_BOOT_FLASH, off, buf, len);
            if (wrong(r != 0, right, "kw_flash_read", off, len, 0))
                return;
            if (right && memcmp(buf, slot_ptr(3, 1) + off, len)) {
                t_fail("offset %X, %u bytes: not the bytes of the flash", off, len);
                return;
            }
        }
}

/* W2 on the NOR: every word of the blocks around each state record, every length at one place; the tried words pass. */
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

/* W1: every slot number and every offset; the tried words of slot 3 and 4 pass. */
static void mark_part(void)
{
    static const uint32_t slots[] = { 3, 4, 0, 1, 2, 5, 6, 7, 255, 256, 0x10003, 0x80000003u, 0xFFFFFFFFu };
    struct edges e;
    uint32_t s, i, slot, off;
    int right, r;

    open_it();
    edges_of(&e, 512, 4);
    for (i = 0; i <= 112; i += 4)                       /* confirm, trial, the four tried words, and what lies between */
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

/* R4: load() with headers that hdr_check() would never let through. */
static void ram_part(void)
{
    struct edges size, place, entry;
    struct kw_img_hdr h;
    uint32_t i, k, s, code;
    int right;

    open_it();
    memset(&h, 0, sizeof(h));
    h.payload_crc = 1;                                  /* no load gets as far as the signature hook */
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
                    continue;                           /* a few long reads are enough */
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
        for (k = 0; k < 4; k++) {                       /* an entry that is a multiple of 4 behind a place that is not, too */
            h.load_addr = BASE + 0x1000 + k;
            h.entry = entry.v[i];
            seen = device_accesses();
            code = load(3, &h);
            if (wrong(code == 0x18, header_right(1500, 0, h.load_addr, h.entry), "load, entry", h.load_addr, h.entry, 0))
                return;
        }
}

/* The number of a tried word is an index into bl1_blk before medium_mark() sees it. */
static void word_part(void)
{
    struct edges e;
    uint32_t i;

    open_it();
    edges_of(&e, 4, 1);
    for (i = 0; i < e.n; i++) {
        if (e.v[i] < 4)
            continue;                                   /* T4 and T5 mark the four words */
        seen = device_accesses();
        if (wrong(mark(3, 0, e.v[i]) != 0, 0, "mark", 3, e.v[i], 0))
            return;
    }
}

/* A stray write to what the driver knows about the device: the next read begins again from the controller reset and brings the
 * right block, a write is refused; no address goes out in the wrong unit or to the wrong area. */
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
            part("R4, the RAM", ram_part);
            part("W1, the word", mark_part);
            part("W1, the index of the word", word_part);
            if (medium < 3)
                part("what the driver knows, damaged", state_part);
        }
        emmc_k.by_byte = 0;
    }
    medium = 3;
    part("W2, the list of places", nor_write_part);
    medium = 4;
    t_opt.stream = 1;
    part("R2, the slot", window_part);
    part("R2, the end of the stream", stream_part);
    t_opt.stream = 0;
    CHECK(run_.out == OUT_BACK, "a part ended early");
}

/* ---- T16 ---- */

/* Requests that begin in the last slot and leave the medium: refused, by whichever guard. A first block so large that its address
 * wraps is not among them: only R2 sees the number before the shift (T15). BL1 begins at 0, 1 and 8. */
static void leave_part(void)
{
    static const uint32_t ask[][2] = { { 895, 2 }, { 896, 1 }, { 897, 1 }, { 1024, 1 }, { 0x10000, 1 }, { 0x700000, 1 } };
    uint32_t i;

    open_it();
    for (i = 0; i < COUNT(ask); i++)
        CHECK(medium_read(4, ask[i][0], ask[i][1], buf), "slot 4, blocks %X + %u: not refused", ask[i][0], ask[i][1]);
}

static uint32_t mark_slot, mark_off;

/* Marks beside the tried words, or in the slots of the ROM. */
static void mark_beside_part(void)
{
    open_it();
    medium_read(mark_slot > 2 ? mark_slot : 3, 1, 1, bl1_blk);
    if (mark_off < 512)
        bl1_blk[mark_off] ^= 0x10;                      /* so that a write changes something */
    CHECK(medium_mark(mark_slot, mark_off), "slot %u, offset %X: not refused", mark_slot, mark_off);
}

/* One field of the header with a number from the edges. */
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

/* Load address beside a multiple of 4, entry on one. */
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
 * limit; what the medium then brings must neither start nor be written. */
static void refused_medium(const char *what, uint32_t code3, uint32_t code4)
{
    t_case("medium %u: %s", medium, what);
    rom_block(medium, 1, 1, 0);
    run();
    CHECK(run_.out == OUT_RESET, "it was not refused: %d", run_.out);
    CHECK(!ev_count(EV_WRITE, 0) && !nor_programs, "it was written");
    if (code4)
        CHECK(share()->reject[2] == code3 && share()->reject[3] == code4, "codes %02X %02X", share()->reject[2], share()->reject[3]);
}

static void wrong_medium(void)
{
    struct img im = good_image(9);

    put_trial_pair(medium, 4, 0);                       /* on trial: BL1 would write if it believed the slot */
    erase_slot(medium, 3);
    if (medium == 3) {
        im.load = im.entry = BASE;
        im.size = END - BASE;
        put_image(3, 3, &im);
        put_image(3, 2, &im);                           /* what lies in slot 2 is an image of type BL1 */
        slot_ptr(3, 2)[5] = 1;
        reseal(slot_ptr(3, 2));
        nor_k.size = 0x20000;                           /* slot 3 shows slot 1, which is empty, and slot 4 shows slot 2 */
        memset(slot_ptr(3, 1), 0xFF, 0x1000);
        refused_medium("a NOR of 128 KiB repeats its contents", 0x11, 0x14);
        nor_k.size = 0;
        put_image(3, 3, &im);
        return;
    }
    emmc_k.blocks = medium == 1 ? 128 : 2048 + 1152;
    refused_medium("an eMMC that ends before slot 4", medium == 1 ? 0x10 : 0x11, 0x10);
    emmc_k.blocks = medium == 1 ? 1024 : 4096;          /* the slots fill it: 512 times a block number is behind its end */
    emmc_k.says_other = 1;
    refused_medium("sectors, but it says byte addresses", 0, 0);
    emmc_k.by_byte = 1;
    refused_medium("byte addresses, but it says sectors", 0, 0);
    emmc_k.by_byte = emmc_k.says_other = 0;
    emmc_k.blocks = 0;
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
        for (i = 0; i < COUNT(beside); i++) {
            if (medium < 3 && beside[i][0] > 2 && beside[i][1] < 512)
                continue;                       /* an eMMC gets the whole block, so its driver sees no word: W1 alone (T15) */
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
                    edge(&e, BASE + 0x1002);            /* inside, and no multiple of 4 */
                }
                for (i = 0; i < e.n; i++)
                    start_with(slot, field, e.v[i]);
            }
        start_beside(3);
        start_beside(4);
        wrong_medium();
    }
}
