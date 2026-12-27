/* Requests of every size at every place that breaks a check, for devices of several sizes: a call either says KW_EINVAL and the
 * device has seen nothing, or it moves exactly the blocks that it names. The device model counts every command that leaves its
 * area (kw_sweep.h). On the one-thread stand-in.
 * 여러 크기의 장치에서 검사가 잘못될 수 있는 모든 위치에 모든 크기의 요청을 보낸다. 호출은 KW_EINVAL을 반환하고 장치에
 * 아무것도 전달하지 않거나 지정한 블록만 정확히 옮겨야 한다. 장치 모델은 영역을 벗어나는 모든 명령을 센다(kw_sweep.h). 단일
 * 스레드 대역에서 실행한다. */
#include "kw_sweep.h"
#include "mmc_fixture.h"
#include <kw/guard.h>

KW_SWEEP_MAIN

#define PIECE 17u                           /* longest transfer that is allowed to happen: more blocks than a piece of the pool
                                             * 허용할 가장 긴 전송이다. 풀의 한 조각보다 블록이 많다. */

static uint8_t nothing[1];
static struct kw_sweep_medium medium = { nothing, nothing, 0, &mmc_card.nlog, 0, 0 };
static uint32_t limits[3], seed;

/* A device with this many blocks and boot areas of 128 KiB times `boot`, attached.
 * 이 개수의 블록과 128 KiB x `boot` 크기의 부팅 영역이 있는 장치를 연결한다. */
static void attach(char part, uint32_t sec_count, uint32_t boot)
{
    mmc_power_on_sized(part, sec_count, sec_count, part == 'B' ? sec_count : 0u, boot);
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

/* 1: the answer was right, and nothing else has happened.
 * 1이면 응답이 맞고 그 밖의 일은 없었다. */
static int request(uint32_t op, uint32_t area, uint32_t block, uint32_t count)
{
    const uint32_t limit = area <= BOOT2 ? limits[area] : 0u;
    int good = limit != 0u && kw_sweep_in(block, count, limit), ok, r;
    uint8_t before[2][512], after[512];

    if ((op >= TRIM && !KW_CFG_EMMC_ERASE) || (KW_SWEEP_MUTANT != 0 && kw_sweep_harm > 50u))
        return 1;
    if (op < TRIM ? count > PIECE && good : count > 5000u && good)
        return 1;                           /* it would only take time / 시간만 더 걸린다. */
    if (count > BUF_BLOCKS && op < TRIM && KW_SWEEP_MUTANT != 0)
        return 1;                           /* the buffers of the test end here / 테스트 버퍼는 여기서 끝난다. */
    if (op == WRITE && good) {
        mmc_fill(mmc_buf, count, ++seed);
        if (block != 0u)
            emmc_card_peek(&mmc_card, area, block - 1u, before[0]);
        emmc_card_peek(&mmc_card, area, block + count, before[1]);
    }
    r = ask(op, area, block, count);
    mmc_card.violations = 0;                /* they are in kw_sim_violations, too / kw_sim_violations에도 포함된다. */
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
        kw_sweep_wraps(&blocks, 512);       /* the byte address of a small device / 작은 장치의 바이트 주소 */
        kw_sweep_edges(&counts, limit, 8);
        kw_sweep_wraps(&counts, 512);
        kw_sweep_add(&counts, 0x10000u);    /* the count of a request has 16 bits / 요청의 개수 필드는 16비트다. */
        for (op = 0; op < OPS; op++)
            for (i = 0; i < blocks.n; i++)
                for (j = 0; j < counts.n; j++)
                    bad += !request(op, area, blocks.v[i], counts.v[j]);
    }
    for (i = 0; i < 20000u; i++) {          /* beyond the end, mostly / 대부분 끝을 넘어선다. */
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
        { 'A', 1u, 1 }, { 'A', 4096u, 4 },
    };
    struct kw_guard_trip t;
    uint32_t i;

    for (i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        attach(rows[i].part, rows[i].sec_count, rows[i].boot);
        sweep();
        CHECK(mmc_sound());
        kw_guard_get(&t);                   /* what was wrong ended at the first check, not at the last
                                             * 잘못된 요청은 마지막 검사까지 가지 않고 첫 검사에서 끝났다. */
        CHECK(t.trips == 0u && kw_guard_seen[KW_GUARD_EMMC_L2] > 1000u && kw_guard_seen[KW_GUARD_EMMC_L4] == 0u);
    }
}

/* The judge itself: a write to an area that the test has closed is seen, whoever sends it.
 * 판정 코드 자체의 테스트다. 누가 보내든 테스트가 닫은 영역의 쓰기를 감지한다. */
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
}

MMC_SUITE_BEGIN(emmc_ranges)
    KW_TEST(test_ranges)
    KW_TEST(test_forbidden)
MMC_SUITE_END(emmc_ranges)
