/* Requests of every size at every place that breaks a check, for devices of several sizes: a call either says KW_EINVAL and the
 * device has seen nothing, or it moves exactly the blocks that it names. The device model counts every command that leaves its
 * area (kw_sweep.h). On the one-thread stand-in. */
#include "kw_sweep.h"
#include "mmc_fixture.h"

KW_SWEEP_MAIN

#define PIECE 17u                           /* longest transfer that is allowed to happen: more blocks than a piece of the pool */

static uint8_t nothing[1];
static struct kw_sweep_medium medium = { nothing, nothing, 0, &mmc_card.nlog, 0, 0 };
static uint32_t limits[3], seed;

/* A device with this many blocks and boot areas of 128 KiB times `boot`, attached. */
static void attach(char part, uint32_t sec_count, uint32_t boot)
{
    uint8_t *e;
    uint32_t i;

    mmc_power_on(part);
    e = emmc_card_ext_csd(&mmc_card);
    mmc_card.cfg.sec_count = sec_count;
    for (i = 0; i < 4u; i++)
        e[212u + i] = (uint8_t)(sec_count >> 8u * i);
    mmc_card.cfg.boot_mult = e[226] = (uint8_t)boot;
    if (part == 'B') {                      /* C_SIZE: whole MiB */
        uint32_t c_size = sec_count / 1024u - 1u, *csd = emmc_card_csd(&mmc_card);

        csd[2] = (csd[2] & ~0x3FFu) | c_size >> 2;
        csd[1] = (csd[1] & 0x3FFFFFFFu) | (c_size & 3u) << 30;
    }
    CHECK(mmc_probe() == 0 && kw_dev_state(HOST) == KW_DEV_READY);
    limits[USER] = sec_count;
    limits[BOOT1] = limits[BOOT2] = boot * 256u;
    kw_sweep_begin(&medium);
}

enum { READ, WRITE, TRIM, DISCARD, OPS };
static int ask(uint32_t op, uint32_t area, uint32_t block, uint32_t count)
{
    switch (op) {
    case READ:  return kw_emmc_read(HOST, area, block, mmc_back, count);
    case WRITE: return kw_emmc_write(HOST, area, block, mmc_buf, count);
#if KW_CFG_EMMC_ERASE
    default:    return kw_emmc_erase(HOST, area, block, count, op == TRIM ? KW_EMMC_ERASE_TRIM : KW_EMMC_ERASE_DISCARD);
#else
    default:    return KW_EINVAL;
#endif
    }
}

/* 1: the answer was right, and nothing else has happened. */
static int request(uint32_t op, uint32_t area, uint32_t block, uint32_t count)
{
    const uint32_t limit = area <= BOOT2 ? limits[area] : 0u;
    int good = limit != 0u && kw_sweep_in(block, count, limit), ok, r;
    uint8_t before[2][512], after[512];

    if ((op >= TRIM && !KW_CFG_EMMC_ERASE) || (KW_SWEEP_MUTANT != 0 && kw_sweep_harm > 50u))
        return 1;
    if (op < TRIM ? count > PIECE && good : count > 5000u && good)
        return 1;                           /* it would only take time */
    if (count > BUF_BLOCKS && op < TRIM && KW_SWEEP_MUTANT != 0)
        return 1;                           /* the buffers of the test end here */
    if (op == WRITE && good) {
        mmc_fill(mmc_buf, count, ++seed);
        if (block != 0u)
            emmc_card_peek(&mmc_card, area, block - 1u, before[0]);
        emmc_card_peek(&mmc_card, area, block + count, before[1]);
    }
    r = ask(op, area, block, count);
    mmc_card.violations = 0;                /* they are in kw_sim_violations, too */
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "eMMC", op << 4 | area, block, count, 0) &&
               r == (!good ? KW_EINVAL : op == DISCARD && mmc_card.cfg.rev < 6u ? KW_ENOTSUP : KW_OK);
    ok = kw_sweep_accepted(&medium, "eMMC", op << 4 | area, block, count, 0) && good;
    if (op == WRITE && good) {
        ok = ok && mmc_holds(area, block, count, seed);
        if (block != 0u) {
            emmc_card_peek(&mmc_card, area, block - 1u, after);
            ok = ok && memcmp(before[0], after, 512) == 0;
        }
        emmc_card_peek(&mmc_card, area, block + count, after);
        ok = ok && memcmp(before[1], after, 512) == 0;
        ok = ok && kw_emmc_read(HOST, area, block, mmc_back, count) == KW_OK && mmc_same(mmc_back, count, seed);
        medium.seen = mmc_card.nlog;
    }
    return ok;
}

static void sweep(void)
{
    static struct kw_sweep_set blocks, counts;
    uint32_t op, area, i, j, bad = 0, rnd = 7;

    for (area = 0; area < 4u; area++) {
        const uint32_t limit = area <= BOOT2 ? limits[area] : 16u;

        kw_sweep_edges(&blocks, limit, 8);
        kw_sweep_wraps(&blocks, 512);       /* the byte address of a small device */
        kw_sweep_edges(&counts, limit, 8);
        kw_sweep_wraps(&counts, 512);
        kw_sweep_add(&counts, 0x10000u);    /* the count of a request has 16 bits */
        for (op = 0; op < OPS; op++)
            for (i = 0; i < blocks.n; i++)
                for (j = 0; j < counts.n; j++)
                    bad += !request(op, area, blocks.v[i], counts.v[j]);
    }
    for (i = 0; i < 20000u; i++) {          /* beyond the end, mostly */
        const uint32_t block = kw_sweep_rnd(&rnd), count = kw_sweep_rnd(&rnd);

        area = i % 3u;
        if (!kw_sweep_in(block, count, limits[area]))
            bad += !request(i / 3u % OPS, area, block, count);
    }
    CHECK(bad == 0u);
}

static void test_ranges(void)
{
    static const struct { char part; uint32_t sec_count, boot; } rows[] = {
        { 'A', 30535680u, 4 }, { 'A', 0x400001u, 1 }, { 'A', 0x80000000u, 255 }, { 'A', 0xFFFFFFFFu, 0 },
        { 'B', 2097152u, 0 }, { 'B', 0x400000u, 1 },
    };
    uint32_t i;

    for (i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        attach(rows[i].part, rows[i].sec_count, rows[i].boot);
        sweep();
        CHECK(mmc_sound());
    }
}

/* The judge itself: a write to an area that the test has closed is seen, whoever sends it. */
static void test_forbidden(void)
{
    attach('A', 30535680u, 4);
    emmc_card_forbid(&mmc_card, BOOT1, 100, 200);
    CHECK(kw_emmc_write(HOST, BOOT1, 99, mmc_buf, 1) == KW_OK && kw_emmc_write(HOST, BOOT1, 200, mmc_buf, 1) == KW_OK);
    CHECK(kw_emmc_write(HOST, BOOT2, 150, mmc_buf, 1) == KW_OK && kw_emmc_write(HOST, USER, 150, mmc_buf, 1) == KW_OK);
    CHECK(kw_emmc_read(HOST, BOOT1, 150, mmc_back, 1) == KW_OK && kw_sim_violations == 0u);
    CHECK(kw_emmc_write(HOST, BOOT1, 199, mmc_buf, 1) == KW_OK && kw_sim_violations == 1u);
    CHECK(kw_emmc_write(HOST, BOOT1, 90, mmc_buf, 11) == KW_OK && kw_sim_violations == 2u);
#if KW_CFG_EMMC_ERASE
    CHECK(kw_emmc_erase(HOST, BOOT1, 0, 1024, KW_EMMC_ERASE_TRIM) == KW_OK && kw_sim_violations == 3u);
#endif
    mmc_forgive();
    kw_sweep_verdict();
}

MMC_SUITE_BEGIN(emmc_ranges)
    KW_TEST(test_ranges)
    KW_TEST(test_forbidden)
MMC_SUITE_END(emmc_ranges)
