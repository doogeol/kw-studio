/* T12, T13: the guards between a number in a header and the wires of a medium or the RAM. They lie in different functions and have
 * limits of their own:
 *   R1  hdr_check()                        sizes, load address and entry against the slot and the code RAM
 *   I   examine(), rom_boot_pair()         the number of the slot, and at most two slots
 *   R2  medium_read()                      the number of the slot, and the blocks of a request against the slot
 *   R3  kw_mmc_read(), kw_flash_read()     first block and block number, each by itself, against the slots on the medium
 *   R4  load()                             the place in RAM and the entry once more, just before RAM is written
 * What gives an address its meaning is guarded as well: the medium that is open and what the driver of the eMMC knows about the
 * device are kept twice, so that a stray write is noticed before a command goes out; what an eMMC says about its addresses is
 * compared with what it does; and a NOR that repeats its contents is found.
 * T12 asks each one directly, because behind a guard that works the next one never sees a bad number: "refused" is the answer
 * and no access to a device. T13 runs whole starts and requests that pass a boundary, and wants no forbidden access
 * (judge_read() of bus.c); tools.guard_mutants takes guards out of the sources and runs both again.
 *
 * What is right is computed here in 64 bits, where nothing wraps, and not with the functions of the ROM. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>

#define BASE   ((uint32_t)KW_DT_CODE_RAM_BASE)
#define SIZE   ((uint32_t)KW_DT_CODE_RAM_SIZE)
#define MEDIUM (KW_DT_BOOT_NOR ? 3u : (uint32_t)KW_DT_BOOT_EMMC)

uint32_t hdr_check(const struct kw_img_hdr *h, uint32_t type);          /* rom_image.c: KW_HOST_STATIC */
uint32_t load(uint32_t slot, const struct kw_img_hdr *h);
extern uint32_t medium_is[2];                                           /* rom_medium.c: KW_HOST_STATIC */
#if KW_DT_BOOT_EMMC
extern uint32_t mmc_state[2];                                           /* mmc_core.c: the same */
#endif

static uint8_t buf[0x100000] __attribute__((aligned(4)));               /* the slots of a medium: more than any request that passes */

/* --- Numbers at which a check can be wrong: around a limit, around the powers of two, around 2^32 / 512 --- */
struct edges { uint32_t v[96], n; };

static void edge(struct edges *e, uint64_t v)
{
    uint32_t i;

    if (v >> 32)
        v = (uint32_t)v;                                /* limit - x below 0: a large number, which is one more of these */
    for (i = 0; i < e->n; i++)
        if (e->v[i] == v)
            return;
    if (e->n == COUNT(e->v))
        t_fail("struct edges is too small");
    else
        e->v[e->n++] = (uint32_t)v;
}

static void edges_of(struct edges *e, uint32_t limit, uint32_t unit)
{
    static const uint8_t power[] = { 8, 9, 12, 16, 22, 24, 31 };
    static const uint32_t more[] = { 0x7FFFFFFFu, 0xFFFFFFFEu, 0xFFFFFFFFu, 0xFFFFFE00u, 0xFFFFFE01u, 0x7FFFFFu, 0x800000u, 0x800001u };
    uint32_t i;

    e->n = 0;
    for (i = 0; i < 2; i++) {
        edge(e, i);
        edge(e, (uint64_t)unit + i);
        edge(e, (uint64_t)limit + i);
        edge(e, (uint64_t)limit - 1 + i);
        edge(e, (uint64_t)limit - unit + i);
        edge(e, (uint64_t)limit + unit + i);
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

/* --- What is right --- */

static uint64_t blocks64(uint64_t n)
{
    return (n + 511) / 512 * 512;
}

static int ram_right(uint32_t payload, uint32_t sig, uint32_t place)
{
    return place >= BASE && place + blocks64(payload) + blocks64(sig) <= (uint64_t)BASE + SIZE;
}

static int header_right(uint32_t type, uint32_t payload, uint32_t sig, uint32_t place, uint32_t entry)
{
    return payload >= 8 && sig <= 4096 && blocks64(payload) + blocks64(sig) <= (type == 1 ? 61440u : 454656u) &&
           place % 4 == 0 && ram_right(payload, sig, place) &&
           entry % 4 == 0 && entry >= place && (uint64_t)entry + 8 <= (uint64_t)place + payload;
}

static const uint16_t sigs[] = { 0, 1, 511, 512, 513, 4095, 4096, 4097, 0x8000, 0xFFFF };

/* --- T12 --- */

static uint32_t medium, seen;           /* parameters of the parts below; device_accesses() before a call */

/* The result of a call that has to be refused, or not. 0 = as expected. A part ends at its first failure: with a guard taken out
 * the next call may read for minutes. */
static int wrong(int refused, int right, const char *what, uint32_t a, uint32_t b, uint32_t c)
{
    if (refused == right)
        t_fail("%s(%x, %x, %x) %s", what, a, b, c, right ? "failed" : "was not refused");
    else if (refused && device_accesses() != seen)
        t_fail("%s(%x, %x, %x) was refused after %u accesses", what, a, b, c, device_accesses() - seen);
    else
        return 0;
    return 1;
}

/* Something to read in every slot, different in each block. */
static void fill_slots(uint32_t m)
{
    uint32_t slot, i, len;
    uint8_t *p;

    for (slot = 1; slot <= 4; slot++) {
        p = slot_at(m, slot);
        len = slot <= 2 ? 0x10000 : 0x70000;
        for (i = 0; i < len; i += 4)
            put32(p + i, i * 0x9E3779B1u + slot);
    }
}

/* Block numbers behind a first block, for a driver whose slots lie in [from, to): at the end of the slots, and those whose sum with
 * the first block wraps to 0, to the beginning and to the last block of the slots, or does so once it is a byte address. */
static void first_blocks(struct edges *b, uint32_t first, uint32_t from, uint32_t to)
{
    const uint32_t v[] = { 0, 1, 7, 8, to - first - 1, to - first, to - first + 1, 0u - first, from - first, to - 1 - first,
                           0x7FFFFFu, 0x800000u - first, 0x80000000u, 0xFFFFFFFFu };
    uint32_t i;

    b->n = 0;
    for (i = 0; i < COUNT(v); i++)
        edge(b, v[i]);
}

/* R1: every pair of payload size and place, and of size and signature; every entry. */
static void ask_header(uint32_t slot, uint32_t payload, uint32_t sig, uint32_t place, uint32_t entry)
{
    static uint8_t file[4096 + 512];
    struct kw_img_hdr h;
    struct img i;
    uint32_t code, want;

    img_init(&i, slot, 1);
    i.size = 8;
    img_build(file, &i);
    put32(file + 12, payload);
    put32(file + 16, place);
    put32(file + 20, entry);
    put32(file + 36, sig << 16);
    put32(file + 124, t_crc32(file, 124));
    memcpy(&h, file, sizeof(h));
    want = header_right(i.type, payload, sig, place, entry) ? 0 : 0x18;
    code = hdr_check(&h, i.type);
    CHECK(code == want, "type %u, payload %x, signature %x, load address %x, entry %x: code %02x, expected %02x", i.type, payload,
          sig, place, entry, code, want);
}

static void header_part(void)
{
    struct edges size, place, entry;
    uint32_t slot, i, k;

    for (slot = 1; slot <= 3; slot += 2) {
        edges_of(&size, slot == 1 ? 61440 : 454656, 512);
        edge(&size, SIZE);
        edge(&size, SIZE + 1);
        edges_of(&place, BASE + SIZE, 512);
        for (i = 0; i < 8; i++)
            edge(&place, BASE - 4 + i);
        for (i = 0; i < size.n; i++) {
            for (k = 0; k < place.n; k++)
                ask_header(slot, size.v[i], 0, place.v[k], place.v[k]);
            for (k = 0; k < COUNT(sigs); k++)
                ask_header(slot, size.v[i], sigs[k], BASE, BASE);
        }
        edges_of(&entry, BASE + 0x1000 + 1500, 8);
        for (i = 0; i < 8; i++)
            edge(&entry, BASE + 0x1000 - 4 + i);
        for (i = 0; i < entry.n; i++)
            ask_header(slot, 1500, 0, BASE + 0x1000, entry.v[i]);
        ask_header(slot, 1500, 0, BASE + 0x1002, BASE + 0x1004);        /* the place alone is no multiple of 4 */
    }
}

/* R2: every slot number and every pair of first block and number of blocks. What passes has the bytes of the slot. */
static void window_part(void)
{
    static const uint32_t slots[] = { 1, 2, 3, 4, 0, 5, 6, 255, 256, 0x10001, 0x80000001u, 0xFFFFFFFFu };
    struct edges e;
    uint32_t s, i, k, slot, len, blk, n;
    int right, r;

    if (medium_open(medium)) {
        t_fail("medium %u does not open", medium);
        return;
    }
    for (s = 0; s < COUNT(slots); s++) {
        slot = slots[s];
        len = slot == 1 || slot == 2 ? 128 : 896;
        edges_of(&e, len, 8);
        for (i = 0; i < e.n; i++)
            for (k = 0; k < e.n; k++) {
                blk = e.v[i];
                n = e.v[k];
                right = slot <= 4 && (uint64_t)blk + n <= len;
                if (right && n && (!slot || medium == 4))
                    continue;                                   /* no slot, or a stream without a sender */
                if (right && n > 2 && !(slot & 1u && !blk && n == len))
                    continue;                                   /* one long read in each size of slot is enough */
                seen = device_accesses();
                r = medium_read(slot, blk, n, buf);
                if (wrong(r != 0, right, "medium_read", slot, blk, n))
                    return;
                if (right && n && memcmp(buf, slot_at(medium, slot) + 512 * blk, 512 * n)) {
                    t_fail("slot %u, blocks %u + %u: not the bytes of the slot", slot, blk, n);
                    return;
                }
            }
    }
}

#if KW_DT_BOOT_STREAM
/* The last block of the largest image file is asked for, the one behind it is not. */
static void stream_part(void)
{
    if (medium_open(KW_MEDIUM_STREAM))
        t_fail("no stream");
    CHECK(medium_read(0, 895, 1, buf) && run.answer_len == 1, "block 895 of the stream: %u blocks asked for", run.answer_len);
    CHECK(medium_read(0, 896, 1, buf) && run.answer_len == 1, "block 896 of the stream: %u blocks asked for", run.answer_len);
    stream_open();                                              /* the stream itself, without the layer above it */
    CHECK(stream_read(896, buf) && run.answer_len == 1, "stream_read(896): %u blocks asked for", run.answer_len);
    CHECK(stream_read(0xFFFFFFFFu, buf) && run.answer_len == 1, "stream_read(FFFFFFFF): %u blocks asked for", run.answer_len);
}
#endif

/* R3 */
#if KW_DT_BOOT_EMMC
static void emmc_part(void)
{
    static const uint32_t areas[] = { 0, 1, 2, 3, 4, 7, 8, 0x48, 255, 256, 0x10001, 0xFFFFFFFFu };
    const uint32_t from = KW_DT_BOOT_EMMC == 2 ? 2048 : 0, to = KW_DT_BOOT_EMMC == 2 ? 4096 : 1024;
    struct edges f, b;
    uint32_t a, i, k, area, first, blk, lba, unit = card.byte_addressed ? 512 : 1, n;
    int right, r;

    if (medium_open(KW_DT_BOOT_EMMC)) {
        t_fail("no eMMC");
        return;
    }
    edges_of(&f, to, 8);
    for (i = 0; i < 3; i++) {
        edge(&f, from - 1 + i);
        edge(&f, from + 128 * i);                               /* first blocks of slots: 128, 256, and 1152 in the user area */
    }
    edge(&f, from + 1152);
    for (a = 0; a < COUNT(areas); a++)
        for (i = 0; i < f.n; i++) {
            area = areas[a];
            first = f.v[i];
            first_blocks(&b, first, from, to);
            for (k = 0; k < b.n; k++) {
                blk = b.v[k];
                right = area <= 2 && first >= from && first <= to && (uint64_t)first + blk < to;
                if (right && !area != (KW_DT_BOOT_EMMC == 2))
                    continue;                                   /* inside the limits of the driver, but no block of a slot */
                seen = device_accesses();
                run.asked = 0;
                r = kw_mmc_read(KW_DEV_BOOT_MMC, area, first, blk, buf);
                if (wrong(r != 0, right, "kw_mmc_read", area, first, blk))
                    return;
                if (!right)
                    continue;
                lba = first + blk;
                n = card.byte_addressed || lba % 512 ? 1 : 2;   /* two: the second one behind it is read first */
                if (memcmp(buf, (area ? boot_area[area - 1] : user_area) + 512 * lba, 512) || run.asked != n ||
                    run.ask[n - 1].arg != lba * unit || run.ask[n - 1].area != area || (n == 2 && run.ask[0].arg != lba + 2)) {
                    t_fail("area %u, block %u: not the bytes of the block, or another one was read, too", area, lba);
                    return;
                }
            }
        }
}

/* What the device says about its addresses is compared with what it does. Every block whose number is a multiple of 512, a legal
 * byte address, inside the slots. */
static void byte_part(void)                             /* a device that counts sectors and says "byte" */
{
    const uint32_t odd = KW_DT_BOOT_EMMC == 2 ? 2049 : 1, area = KW_DT_BOOT_EMMC == 2 ? 0 : 1;
    uint32_t slot, i;

    CHECK(kw_mmc_init(KW_DEV_BOOT_MMC), "it was believed");
    CHECK(run.asked == 1 && run.ask[0].arg == odd && run.ask[0].area == area && run.ask[0].data, "%u blocks read, the first is %x of area %u",
          run.asked, run.ask[0].arg, run.ask[0].area);
    for (slot = 1; slot <= 4; slot++) {
        run.asked = 0;
        CHECK(kw_mmc_read(KW_DEV_BOOT_MMC, KW_DT_BOOT_EMMC == 2 ? 0 : 2 - slot % 2, (uint32_t)(slot_at(KW_DT_BOOT_EMMC, slot) -
              (KW_DT_BOOT_EMMC == 2 ? user_area : boot_area[1 - slot % 2])) / 512, 0, buf), "slot %u was read", slot);
        for (i = 0; i < run.asked && i < COUNT(run.ask); i++)
            CHECK(run.ask[i].arg == odd, "slot %u: CMD17 %x after the device was refused", slot, run.ask[i].arg);
    }
}

static void true_byte_part(void)
{
    const uint32_t odd = KW_DT_BOOT_EMMC == 2 ? 2049 : 1;

    CHECK(!kw_mmc_init(KW_DEV_BOOT_MMC), "it was refused");
    CHECK(run.asked == 1 && run.ask[0].arg == odd && !run.ask[0].data && run.inits == 2, "%u blocks asked for, the first %x; %u identifications",
          run.asked, run.ask[0].arg, run.inits);
}

/* The ROM relies on it that a device with byte addresses refuses a block at an address that is no multiple of 512. One that
 * delivers it cannot be told from one that counts sectors, and is no boot medium. */
static void any_byte_part(void)
{
    CHECK(kw_mmc_init(KW_DEV_BOOT_MMC) && run.asked == 1 && run.ask[0].data, "it was believed");
}

static void sector_part(void)                           /* a true one, or a device with byte addresses that says "sector" */
{
    const uint32_t from = KW_DT_BOOT_EMMC == 2 ? 2048 : 0, to = KW_DT_BOOT_EMMC == 2 ? 4096 : 1024;
    uint32_t area, lba, i;
    int r;

    CHECK(!kw_mmc_init(KW_DEV_BOOT_MMC), "it was refused");
    for (area = KW_DT_BOOT_EMMC == 2 ? 0 : 1; area <= (KW_DT_BOOT_EMMC == 2 ? 0u : 2u); area++)
        for (lba = from; lba < to; lba += 512) {
            run.asked = 0;
            r = kw_mmc_read(KW_DEV_BOOT_MMC, area, from, lba - from, buf);
            CHECK((r != 0) == card.byte_addressed, "area %u, block %u: result %d", area, lba, r);
            CHECK(run.asked && run.asked <= COUNT(run.ask), "%u blocks asked for", run.asked);
            for (i = 0; card.byte_addressed && i < run.asked; i++)
                CHECK(!run.ask[i].data, "area %u, block %u: a foreign block came for CMD17 %x", area, lba, run.ask[i].arg);
            if (!card.byte_addressed)
                CHECK(run.asked == 2 && run.ask[0].arg == lba + 2 && run.ask[1].arg == lba &&
                      !memcmp(buf, (area ? boot_area[area - 1] : user_area) + 512 * lba, 512),
                      "area %u, block %u: %u blocks asked for, or the wrong bytes", area, lba, run.asked);
        }
}

static void addresses(const char *what, int by_byte, int says_other, void (*fn)(void))
{
    t_case("what the device says: %s", what);
    world_new();
    fill_slots(KW_DT_BOOT_EMMC);
    card.byte_addressed = by_byte;
    card.says_other = says_other;
    card.misalign_ok = fn == any_byte_part;
    if (boot_part(fn) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
}
#endif

#if KW_DT_BOOT_NOR
static void nor_part(void)
{
    struct edges f, b;
    uint32_t i, k, first, blk;
    int right, r;

    if (medium_open(3)) {
        t_fail("no NOR");
        return;
    }
    edges_of(&f, 2048, 8);
    edge(&f, 128);
    edge(&f, 1152);
    for (i = 0; i < f.n; i++) {
        first = f.v[i];
        first_blocks(&b, first, 0, 2048);
        for (k = 0; k < b.n; k++) {
            blk = b.v[k];
            right = first <= 2048 && (uint64_t)first + blk < 2048;
            seen = device_accesses();
            buf[512] = 0x5A;
            r = kw_flash_read(KW_DEV_BOOT_FLASH, first, blk, buf);
            if (wrong(r != 0, right, "kw_flash_read", first, blk, 0))
                return;
            if (right && (memcmp(buf, nor_mem + 512 * (first + blk), 512) || buf[512] != 0x5A)) {
                t_fail("block %u + %u: not the bytes of the flash", first, blk);
                return;
            }
        }
    }
}

/* A NOR that is smaller than the slots shows the header of every slot again, 0x80000 further on. The header goes through the chip,
 * as in examine(). */
static uint32_t copied;                                 /* the slot whose header lies at its partner, too; 0 = none */

static void repeat_part(void)
{
    struct kw_img_hdr h;
    uint32_t slot;
    int small = nor.size && nor.size < NOR_SIZE, want, r;

    if (medium_open(3))
        t_fail("no NOR");
    for (slot = 1; slot <= 4; slot++) {
        CHECK(!medium_read(slot, 0, 1, rom_blk), "slot %u cannot be read", slot);
        memcpy(&h, rom_blk, sizeof(h));
        want = small || slot == copied || (copied % 2 == 0 && copied && slot == 6 - copied);    /* 2 and 4: each other's partner */
        r = medium_repeats(slot, &h);
        CHECK(r == want, "slot %u: %d", slot, r);
    }
    seen = device_accesses();
    CHECK(medium_repeats(0, &h) && medium_repeats(5, &h) && medium_repeats(0xFFFFFFFFu, &h) && device_accesses() == seen,
          "a slot that does not exist");
    CHECK(!medium_read(1, 0, 1, rom_blk), "slot 1 cannot be read");
    memcpy(&h, rom_blk, sizeof(h));
    nor.spi_dead = SPI_READS_0;
    CHECK(medium_repeats(1, &h) == 1, "a flash that cannot be read");
}

static void repeats(void)
{
    static const uint32_t sizes[] = { 0x10000, 0x20000, 0x40000, 0x80000, 0x100000, 0x200000 };
    uint32_t i, slot;

    for (i = 0; i < COUNT(sizes) + 4; i++) {
        copied = i < COUNT(sizes) ? 0 : i - COUNT(sizes) + 1;
        if (copied)
            t_case("the header of slot %u a second time, on a NOR of full size", copied);
        else
            t_case("a NOR of %u KiB", sizes[i] / 1024);
        world_new();
        for (slot = 1; slot <= 4; slot++)
            put(3, slot, slot, 1);
        if (copied) {
            memcpy(nor_mem + ((uint32_t)(slot_at(3, copied) - nor_mem) ^ 0x80000u), slot_at(3, copied), 512);
        } else {
            nor.size = sizes[i];
        }
        if (boot_part(repeat_part) != RETURNED)
            t_fail("it did not come back: %u", run.outcome);
    }
}
#endif

/* Anything but a NOR is never asked. */
static void no_repeat_part(void)
{
    struct kw_img_hdr h;
    uint32_t slot;

    if (medium_open(medium))
        t_fail("medium %u does not open", medium);
    memset(&h, 0, sizeof(h));
    seen = device_accesses();
    for (slot = 0; slot <= 5; slot++)
        CHECK(!medium_repeats(slot, &h) && device_accesses() == seen, "slot %u", slot);
}

/* I: the slot numbers and the number of slots that the image layer is asked for. */
static const uint32_t no_slot[] = { 5, 6, 255, 0x80000003u, 0xFFFFFFFFu };

static void slot_part(void)
{
    uint8_t before[48];
    uint32_t i, code;

    if (medium_open(medium))
        t_fail("medium %u does not open", medium);
    memcpy(before, data_ram, sizeof(before));
    for (i = 0; i < COUNT(no_slot); i++) {
        seen = device_accesses();
        code = rom_boot_pair(KW_IMG_TYPE_FW, no_slot[i], 1, 0, 1);
        CHECK(code == KW_RJ_NONE && device_accesses() == seen && !memcmp(before, data_ram, sizeof(before)),
              "slot %x: code %02x, %u accesses, or the shared block changed", no_slot[i], code, device_accesses() - seen);
    }
}

static void pair_part(void)                             /* struct cand c[2]: the sanitizer sees a third one */
{
    if (medium_open(medium))
        t_fail("medium %u does not open", medium);
    CHECK(rom_boot_pair(KW_IMG_TYPE_FW, 3, 3, 0, 1) == KW_RJ_MAGIC, "three slots");
    CHECK(rom_boot_pair(KW_IMG_TYPE_FW, 3, 0xFFFFFFFFu, 0, 1) == KW_RJ_MAGIC, "all slots there are");
}

/* A stray write to the name of the medium that is open: nothing is read from another one. */
static void copy_part(void)
{
    static const uint32_t codes[] = { 0, 1, 2, 3, 4, 0x100, 0xFFFFFFFFu };
    uint32_t i, slot, n;
#if KW_DT_BOOT_EMMC
    mmc_state[0] = mmc_state[1] = 0;                            /* as after a reset: no eMMC was identified */
#endif

    for (i = 0; i < 64 + COUNT(codes); i++) {
        if (medium_open(medium))
            t_fail("medium %u does not open", medium);
        if (medium != 4 && medium_read(1 + i % 4, 9, 1, buf) + memcmp(buf, slot_at(medium, 1 + i % 4) + 512 * 9, 512)) {
            t_fail("damage %u: slot %u cannot be read before it", i, 1 + i % 4);
            return;
        }
        if (i < 64)
            medium_is[i / 32] ^= 1u << i % 32;
        else if (codes[i - 64] == medium)
            continue;
        else
            medium_is[0] = codes[i - 64];
        for (slot = 0; slot <= 4; slot++) {
            seen = device_accesses();
            if (wrong(medium_read(slot, 0, 1, buf) != 0, 0, "medium_read, medium damaged", slot, medium_is[0], medium_is[1]))
                return;
        }
        /* The end of the start: an eMMC still gets its CMD0; a host that was never started, maybe without a clock, is left alone. */
        n = run.commands;
        seen = device_accesses();
        medium_close();
        CHECK(run.commands - n == (medium == KW_DT_BOOT_EMMC) && (medium == KW_DT_BOOT_EMMC || device_accesses() == seen),
              "damage %u: %u commands and %u accesses at the end", i, run.commands - n, device_accesses() - seen);
    }
}

/* R4: load() with headers that hdr_check() would never let through. */
static void ram_part(void)
{
    struct edges size, place, entry;
    struct kw_img_hdr h;
    uint32_t i, k, s, code;
    int right;

    if (medium_open(MEDIUM)) {
        t_fail("no medium");
        return;
    }
    memset(&h, 0, sizeof(h));
    edges_of(&size, SIZE, 512);
    edges_of(&place, BASE + SIZE, 512);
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
                if (right && blocks64(h.payload_size) + h.sig_size > 1024 && !(h.load_addr == BASE && h.payload_size == SIZE))
                    continue;                                   /* a few long reads are enough */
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
        for (k = 0; k < 4; k++) {                               /* an entry that is a multiple of 4 behind a place that is not, too */
            h.load_addr = BASE + 0x1000 + k;
            h.entry = entry.v[i];
            seen = device_accesses();
            code = load(3, &h);
            if (wrong(code == 0x18, header_right(2, 1500, 0, h.load_addr, h.entry), "load, entry", h.load_addr, h.entry, 0))
                return;
        }
}

#if KW_DT_BOOT_EMMC
/* A stray write to what the driver knows about the device. The next read begins again from the controller reset and brings the
 * right block; no address goes out in the wrong unit or to the wrong area. */
static void state_part(void)
{
    uint32_t i, slot;

    if (medium_open(KW_DT_BOOT_EMMC)) {
        t_fail("no eMMC");
        return;
    }
    for (i = 0; i < 68; i++) {
        slot = 1 + i % 4;
        if (medium_read(slot, 1, 1, buf)) {
            t_fail("slot %u cannot be read", slot);
            return;
        }
        if (i < 64)
            mmc_state[i / 32] ^= 1u << i % 32;
        else
            mmc_state[0] = mmc_state[1] = i == 64 ? 0 : i == 65 ? 0xFFFFFFFFu : i == 66 ? 0x100 : 1;
        if (medium_read(slot, 9, 1, buf) || memcmp(buf, slot_at(medium, slot) + 512 * 9, 512) || mmc_state[0] != ~mmc_state[1]) {
            t_fail("damage %u: not the bytes of slot %u", i, slot);
            return;
        }
    }
}
#endif

static void part(const char *what, uint32_t m, void (*fn)(void))
{
    t_case("%s, medium %u", what, m);
    world_new();
    medium = m;
    if (boot_part(fn) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
}

static void filled_part(const char *what, uint32_t m, void (*fn)(void))
{
    t_case("%s, medium %u", what, m);
    world_new();
    fill_slots(m);
    medium = m;
    if (boot_part(fn) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
}

void test_guards(void)
{
    part("R1, the header", 0, header_part);
#if KW_DT_BOOT_EMMC
    filled_part("R2, the slot", KW_DT_BOOT_EMMC, window_part);
    filled_part("R3, the end of the slots", KW_DT_BOOT_EMMC, emmc_part);
    t_case("R3, a device with byte addresses");
    world_new();
    fill_slots(KW_DT_BOOT_EMMC);
    card.byte_addressed = 1;
    if (boot_part(emmc_part) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
    filled_part("what the driver knows, damaged", KW_DT_BOOT_EMMC, state_part);
    t_case("what the driver knows, damaged: a device with byte addresses");
    world_new();
    fill_slots(KW_DT_BOOT_EMMC);
    card.byte_addressed = 1;
    if (boot_part(state_part) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
    addresses("byte, and it counts sectors", 0, 1, byte_part);
    addresses("byte, and so it is", 1, 0, true_byte_part);
    addresses("byte, and it delivers a block at any of them", 1, 0, any_byte_part);
    addresses("sector, and it counts bytes", 1, 1, sector_part);
    addresses("sector, and so it is", 0, 0, sector_part);
    filled_part("I, the number of the slot", KW_DT_BOOT_EMMC, slot_part);
    filled_part("I, two slots", KW_DT_BOOT_EMMC, pair_part);
    filled_part("the medium that is open, damaged", KW_DT_BOOT_EMMC, copy_part);
    part("a second header is looked for on a NOR only", KW_DT_BOOT_EMMC, no_repeat_part);
#endif
#if KW_DT_BOOT_NOR
    filled_part("R2, the slot", 3, window_part);
    filled_part("R3, the end of the slots", 3, nor_part);
    filled_part("I, the number of the slot", 3, slot_part);
    filled_part("I, two slots", 3, pair_part);
    filled_part("the medium that is open, damaged", 3, copy_part);
    repeats();
#endif
#if KW_DT_BOOT_STREAM
    part("the medium that is open, damaged", 4, copy_part);
    part("a second header is looked for on a NOR only", 4, no_repeat_part);
    part("R2, the slot", 4, window_part);
    part("R2, the end of the stream", 4, stream_part);
#endif
    part("R4, the RAM", MEDIUM, ram_part);
    world_new();
}

/* --- T13 --- */

/* Requests that begin in the last slot and leave the medium: refused, by whichever guard. Then, for every slot, first blocks so
 * large that a sum or a byte address made of them wraps. */
static void leave_part(void)
{
    static const uint32_t ask[][2] = { { 895, 2 }, { 896, 1 }, { 897, 1 }, { 1024, 1 }, { 0x10000, 1 }, { 0x700000, 1 } };
    static const uint32_t at[5] = { 0, 0, 128, 256, 1152 };     /* first block of each slot: NOR, and user area + 2048 */
    uint32_t i, slot;

    if (medium_open(medium))
        t_fail("medium %u does not open", medium);
    for (i = 0; i < COUNT(ask); i++)
        CHECK(medium_read(4, ask[i][0], ask[i][1], buf), "slot 4, blocks %x + %u: not refused", ask[i][0], ask[i][1]);
    for (slot = 1; slot <= 4; slot++)
        for (i = 0; i < 10; i++) {
            const uint32_t wrap[] = { 0xFFFFFFFFu, 0u - 2048u - at[slot], 0u - at[slot], 0x80000000u, 0x7FFFFFu };

            if (!wrap[i / 2])
                continue;                                       /* slot 1 begins at 0 on the NOR */
            seen = device_accesses();
            CHECK(medium_read(slot, wrap[i / 2], 1 + i % 2, buf) && device_accesses() == seen, "slot %u, blocks %x + %u: not refused",
                  slot, wrap[i / 2], 1 + i % 2);
        }
}

static void no_slot_part(void)
{
    uint32_t i;

    if (medium_open(medium))
        t_fail("medium %u does not open", medium);
    for (i = 0; i < COUNT(no_slot); i++)
        CHECK(!rom_boot_pair(KW_IMG_TYPE_FW, no_slot[i], 1, 0, 1), "slot %x", no_slot[i]);
}

/* One header field with a number from the edges, in one slot of one medium. */
static void start_with(uint32_t m, uint32_t slot, uint32_t field, uint32_t v)
{
    static const char *const name[] = { "payload_size", "load_addr", "entry", "sig_size" };
    struct img i;
    uint32_t payload;
    int right;

    t_case("medium %u, slot %u, %s %x", m, slot, name[field], v);
    world_new();
    img_init(&i, slot, 5);
    if (field == 1 || field == 2)
        i.entry = v;
    if (field == 1)
        i.load = v;
    if (field == 3)
        i.sig_size = (uint16_t)v;
    payload = field == 0 ? v : i.size;
    right = header_right(i.type, payload, i.sig_size, i.load, i.entry);
    if (field == 0 && (right || !v))
        i.size = v;
    else if (field == 0)
        i.claim = v;
    if (i.sig_size > 4096)                              /* the header says so; the slot keeps its size */
        i.sig_size = 4096;
    img_put(m, slot, &i);
    if (field == 3 && v > 4096) {
        uint8_t *p = slot_at(m, slot);

        put32(p + 36, (get32(p + 36) & 0xFFFFu) | v << 16);
        put32(p + 124, t_crc32(p, 124));
    }
    start.only_slot = slot;
#ifdef KW_TEST_ENV
    start.media = m;
    start.stream_allowed = 0;
#endif
    boot();
    CHECK((run.outcome == STARTED) == right, "outcome %u", run.outcome);
    expect_reject(slot, right ? 0x01 : 0x18);
}

static uint32_t img_place(uint32_t slot)
{
    struct img i;

    img_init(&i, slot, 1);
    return i.load;
}

/* Load address beside a multiple of 4, entry on one. */
static void start_beside(uint32_t m, uint32_t slot)
{
    struct img i;

    t_case("medium %u, slot %u, load address beside the entry", m, slot);
    world_new();
    img_init(&i, slot, 5);
    i.entry = i.load + 4;
    i.load += 2;
    img_put(m, slot, &i);
    start.only_slot = slot;
#ifdef KW_TEST_ENV
    start.media = m;
    start.stream_allowed = 0;
#endif
    boot();
    CHECK(run.outcome == GAVE_UP, "outcome %u", run.outcome);
    expect_reject(slot, 0x18);
}

/* A medium that is not what the board or the device itself says. The ROM asks for no capacity, so nothing it is told can move a
 * limit; what the medium then brings must not start. */
static void refused_medium(uint32_t m, const char *what)
{
    t_case("medium %u: %s", m, what);
    world_new();
#ifdef KW_TEST_ENV
    start.media = m;
    start.stream_allowed = 0;
#endif
}

static void wrong_medium(uint32_t m)
{
    struct img i;
    uint32_t slot, k;

    if (m == 3) {
        refused_medium(m, "a NOR of 256 KiB repeats its contents");
        nor.size = 0x40000;                             /* slot 4 shows slot 2; the payload of slot 3 ends in slot 1 */
        img_init(&i, 2, 5);
        i.bad_payload = 1;
        img_put(m, 2, &i);
        if (SIZE >= 0x20000) {
            img_init(&i, 3, 5);
            i.load = i.entry = BASE;
            i.size = 0x20000;
            img_put(m, 3, &i);
        }
        put(m, 4, 6, 1);
        boot();
        CHECK(run.outcome == GAVE_UP, "outcome %u", run.outcome);
        expect_reject(2, 0x10);                         /* its header shows up a second time: no payload is read any more */
        expect_reject(3, SIZE >= 0x20000 ? 0x10 : 0x11);
        expect_reject(4, 0x14);
        CHECK(!run.payload_blocks, "%u blocks of a payload were read", run.payload_blocks);
        for (k = 0x10000; k <= 0x200000; k *= 2) {
            t_case("medium %u: a NOR of %u KiB with an image in every slot", m, k / 1024);
            world_new();
#ifdef KW_TEST_ENV
            start.media = m;
            start.stream_allowed = 0;
#endif
            nor.size = k;
            for (slot = 1; slot <= 4; slot++)
                put(m, slot, 5, 1);
            boot();
            if (k >= NOR_SIZE) {
                expect_start(3, 1, 1, 0);
                continue;
            }
            CHECK(run.outcome == GAVE_UP && !run.payload_blocks, "outcome %u, %u blocks of a payload were read", run.outcome,
                  run.payload_blocks);
            for (slot = 1; slot <= 4; slot++)           /* 0x14: what it shows is the header of the other type */
                CHECK(run.reject[slot] >= 0x10 && run.reject[slot] <= 0x1B, "slot %u: code %02x", slot, run.reject[slot]);
        }
        return;
    }
    for (k = 0; k < 2; k++) {
        refused_medium(m, k ? "an eMMC that ends in the payload of slot 4" : "an eMMC that ends before slot 4");
        card.blocks = (m == 1 ? 128 : 2048 + 1152) + (k ? 9 : 0);
        put(m, 4, 5, 1);
        boot();
        CHECK(run.outcome == GAVE_UP, "outcome %u", run.outcome);
        expect_reject(4, k ? 0x20 : 0x10);
    }
    for (k = 0; k < 2; k++) {
        refused_medium(m, k ? "byte addresses, but it says sectors" : "sectors, but it says byte addresses");
        card.says_other = 1;
        card.byte_addressed = (int)k;
        for (slot = 1; slot <= 4; slot++)
            put(m, slot, 5, 1);
        boot();                                         /* STOPPED: the judge has reported it */
        CHECK(run.outcome == GAVE_UP || run.outcome == STOPPED, "outcome %u", run.outcome);
    }
}

static void starts_on(uint32_t m)
{
    struct edges e;
    uint32_t slot, field, i;

    t_case("medium %u: requests over the end of the slots", m);
    world_new();
    medium = m;
    start.only_slot = 4;
    if (boot_part(leave_part) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
    t_case("medium %u: slots that do not exist", m);
    world_new();
    medium = m;
    if (boot_part(no_slot_part) != RETURNED)
        t_fail("it did not come back: %u", run.outcome);
    for (slot = 1; slot <= 4; slot++)
        for (field = 0; field < 4; field++) {
            if (field == 0) {
                edges_of(&e, slot <= 2 ? 61440 : 454656, 512);
                edge(&e, SIZE);
            } else if (field == 3) {
                for (e.n = 0; e.n < COUNT(sigs); e.n++)
                    e.v[e.n] = sigs[e.n];
            } else {
                edges_of(&e, BASE + SIZE, 512);
                edge(&e, BASE);
                edge(&e, BASE - 4);
                edge(&e, KW_DT_DATA_RAM_BASE);
                edge(&e, img_place(slot) + 2);                  /* inside, and no multiple of 4 */
            }
            for (i = 0; i < e.n; i++)
                start_with(m, slot, field, e.v[i]);
        }
    for (slot = 1; slot <= 4; slot++)
        start_beside(m, slot);
    wrong_medium(m);
}

void test_nothing_through(void)
{
    if (KW_DT_BOOT_EMMC)
        starts_on(KW_DT_BOOT_EMMC);
    if (KW_DT_BOOT_NOR)
        starts_on(3);
    world_new();
}
