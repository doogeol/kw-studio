/* T2: which slot starts. For every combination of slot contents, versions and request the ROM must agree with
 * ref_select() (reference.c), a program written from the text of contract 4.1: slot, how and all four reject codes. */
#include "harness.h"
#include "tests.h"
#include "mkimg.h"
#include "reference.h"

enum content { ERASED, ZEROS, TORN_HEADER, BAD_PAYLOAD, BAD_CONFIRMED, UNCONFIRMED, CONFIRMED, STALE_CONFIRM, CONTENTS,
               NEEDS_BL1 };             /* a confirmed firmware with min_bl1 = 1: only for a firmware slot */
static const char *const content_name[] = { "FF", "00", "torn", "bad", "bad+C", "U", "C", "stale", "", "min_bl1" };

static struct ref_slot want[5];

static void fill(uint32_t medium, uint32_t slot, enum content c, uint32_t version)
{
    struct ref_slot *r = &want[slot];
    uint8_t *p = slot_at(medium, slot);
    struct img i;

    *r = (struct ref_slot){ .version = version, .confirmed = c == BAD_CONFIRMED || c == CONFIRMED || c == NEEDS_BL1 };
    if (c == ERASED || c == ZEROS) {
        memset(p, c == ERASED ? 0xFF : 0x00, 0x2000);
        r->reject = 0x11;
        return;
    }
    img_init(&i, slot, version);
    i.confirmed = c == BAD_CONFIRMED || c == CONFIRMED || c == NEEDS_BL1 || c == STALE_CONFIRM;
    if (c == STALE_CONFIRM)
        i.state_xor = 0x00400000u;                      /* the confirmation of another image */
    i.min_bl1 = c == NEEDS_BL1;
    i.bad_payload = c == BAD_PAYLOAD || c == BAD_CONFIRMED;
    img_build(p, &i);
    if (c == TORN_HEADER)
        memset(p + 64, 0xFF, 64);
    r->reject = c == TORN_HEADER ? 0x13 : c == NEEDS_BL1 ? 0x1A : 0;
    r->load = i.bad_payload ? 0x21 : 0;
}

static void compare(uint32_t medium, uint32_t cmd)
{
    struct ref_result r = ref_select(want, cmd);
    uint32_t s;

    start.req[0] = 0;
    if (cmd)
        request(cmd);
    boot();
    if (r.slot)
        expect_start(medium, r.slot, r.how, 0);
    else
        CHECK(run.outcome == GAVE_UP, "slot %u started, nothing should", run.slot);
    for (s = 1; s <= 4; s++)
        expect_reject(s, r.code[s]);
}

static void only(uint32_t medium)       /* this medium and no stream: nothing else can start and no time is lost */
{
    world_new();
#ifdef KW_TEST_ENV
    start.media = medium;
    start.stream_allowed = 0;
#else
    (void)medium;
#endif
}

/* One pair in all states, the other pair empty. */
static void single_pair(uint32_t medium)
{
    static const uint32_t versions[3][2] = { { 5, 4 }, { 5, 5 }, { 5, 6 } };
    uint32_t a, ca, cb, v, q;

    only(medium);
    for (a = 1; a <= 3; a += 2)
        for (ca = 0; ca < CONTENTS; ca++)
            for (cb = 0; cb < CONTENTS; cb++)
                for (v = 0; v < 3; v++) {
                    fill(medium, 4 - a, ERASED, 0);
                    fill(medium, 5 - a, ERASED, 0);
                    fill(medium, a, (enum content)ca, versions[v][0]);
                    fill(medium, a + 1, (enum content)cb, versions[v][1]);
                    for (q = 0; q < 4; q++) {
                        /* none, copy A, copy B, copy A of the other pair */
                        uint32_t cmd = q == 3 ? (a == 1 ? 0x04 : 0x01) : a == 1 ? q : q << 2;

                        t_case("medium %u, slot %u %s v%u, slot %u %s v%u, request %02x", medium, a, content_name[ca],
                               versions[v][0], a + 1, content_name[cb], versions[v][1], cmd);
                        compare(medium, cmd);
                    }
                }
}

/* Both pairs: every slot in the states that lead to different ways, with every request. */
static void both_pairs(uint32_t medium)
{
    static const enum content bl1[] = { ERASED, BAD_CONFIRMED, UNCONFIRMED, CONFIRMED };
    static const enum content fw[] = { ERASED, BAD_CONFIRMED, UNCONFIRMED, CONFIRMED, NEEDS_BL1 };
    uint32_t a, b, c, d, q;

    only(medium);
    for (a = 0; a < COUNT(bl1); a++)
        for (b = 0; b < COUNT(bl1); b++)
            for (c = 0; c < COUNT(fw); c++)
                for (d = 0; d < COUNT(fw); d++) {
                    fill(medium, 1, bl1[a], 1);
                    fill(medium, 2, bl1[b], 2);
                    fill(medium, 3, fw[c], 7);
                    fill(medium, 4, fw[d], 6);
                    for (q = 0; q < 9; q++) {
                        uint32_t cmd = q % 3 | q / 3 << 2;

                        t_case("medium %u, slots %s %s %s %s, request %02x", medium, content_name[bl1[a]],
                               content_name[bl1[b]], content_name[fw[c]], content_name[fw[d]], cmd);
                        compare(medium, cmd);
                    }
                }
}

/* Versions are unsigned 32-bit numbers. */
static void version_order(uint32_t medium)
{
    static const uint32_t v[] = { 0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF };
    uint32_t a, b;

    only(medium);
    for (a = 0; a < COUNT(v); a++)
        for (b = 0; b < COUNT(v); b++) {
            fill(medium, 1, CONFIRMED, v[a]);
            fill(medium, 2, CONFIRMED, v[b]);
            fill(medium, 3, ERASED, 0);
            fill(medium, 4, ERASED, 0);
            t_case("versions %08x and %08x", v[a], v[b]);
            compare(medium, 0);
        }
}

/* The first BL1 ever installed on a device that runs without one: it hangs. The confirmed firmware must come back at
 * the next start and at every later one. RAM (the request) survives a warm reset. */
static void first_bl1(uint32_t medium)
{
    uint32_t n;

    only(medium);
    fill(medium, 3, CONFIRMED, 1);
    t_case("story: shipped without BL1");
    boot();
    expect_start(medium, 3, 1, 0);

    fill(medium, 1, UNCONFIRMED, 1);
    request(0x0A01);
    start.cold = 0;
    t_case("story: the new BL1 on trial");
    boot();
    expect_start(medium, 1, 2, 0);
    for (n = 0; n < 3; n++) {
        memcpy(start.req, data_ram + 36, 12);
        t_case("story: start %u after the hang", n + 1);
        boot();
        expect_start(medium, 3, 1, 0);
        expect_reject(1, 0x02);
    }
    start.cold = 1;
    start.req[0] = 0xA5A5A5A5u;
    t_case("story: power cycle");
    boot();
    expect_start(medium, 3, 1, 0);
}

/* The state block of a slot cannot be read, although everything before its end arrives: what a power cut in the write of a state
 * word may leave on an eMMC (contract 4.4). Without the error the image would be confirmed: its word is among what was read. */
static void lose_state(uint32_t medium, uint32_t slot, int kind)
{
    const uint8_t *p = slot_at(medium, slot);

    if (medium == 3) {
        nor.bad_block = (uint32_t)(p - nor_mem) / 512 + 1;
        return;
    }
    card.bad = kind;
    card.bad_area = medium == 1 ? 2 - slot % 2 : 0;
    card.bad_lba = (uint32_t)(p - (medium == 1 ? boot_area[1 - slot % 2] : user_area)) / 512 + 1;
    card.bad_times = 1000;
}

static void lost_state(uint32_t medium)
{
    uint32_t slot, partner;
    int kind, kinds = medium == 3 ? 1 : BAD_SHORT;

    for (slot = 1; slot <= 4; slot++)
        for (kind = 1; kind <= kinds; kind++) {
            partner = slot <= 2 ? 3 - slot : 7 - slot;
            only(medium);
            t_case("medium %u, slot %u alone, its state block cannot be read, kind %d", medium, slot, kind);
            put(medium, slot, 5, 1);
            lose_state(medium, slot, kind);
            boot();
            expect_start(medium, slot, 3, 0);
            expect_reject(slot, 0x01);
            expect_reject(partner, 0x11);

            t_case("the same, and the request names it");
            request(slot <= 2 ? slot : (slot - 2) << 2);
            boot();
            expect_start(medium, slot, 2, 0);

            t_case("the same beside a confirmed image of a lower version");
            start.req[0] = 0;
            put(medium, partner, 4, 1);
            boot();
            expect_start(medium, partner, 1, 0);
            expect_reject(slot, 0x02);

            t_case("the same beside an unconfirmed image of a higher version");
            put(medium, partner, 6, 0);
            boot();
            expect_start(medium, partner, 3, 0);
            expect_reject(slot, 0x02);

            t_case("the same, and that image is damaged");
            slot_at(medium, partner)[0x1000] ^= 1;
            boot();
            expect_start(medium, slot, 3, 0);
            expect_reject(partner, 0x21);

            if (slot > 2)
                continue;
            t_case("the same, and the other pair has a confirmed firmware");
            put(medium, 3, 1, 1);
            boot();
            expect_start(medium, 3, 1, 0);
            expect_reject(slot, 0x02);
        }
}

void test_select(void)
{
    static const uint32_t media[] = { KW_DT_BOOT_EMMC, KW_DT_BOOT_NOR ? 3 : 0 };
    uint32_t m;

    for (m = 0; m < COUNT(media); m++)
        if (media[m]) {
            single_pair(media[m]);
            version_order(media[m]);
            first_bl1(media[m]);
            lost_state(media[m]);
        }
    both_pairs(KW_DT_BOOT_EMMC ? KW_DT_BOOT_EMMC : 3);
}
