/* The cases of the PL080 and the PL081 alone: the words in their registers, chains of blocks, the end of a transfer as this
 * controller reports it, its errata and its wiring. See dma_bench.h and bench_pl080.h.
 * PL080과 PL081 전용 테스트다. 레지스터 값과 블록 체인, 컨트롤러가 전송 끝을 알리는 방식, 정오표와 배선을 검사한다.
 * dma_bench.h와 bench_pl080.h를 참고한다. */
#include <stdio.h>
#include <string.h>
#include <kw/dtcfg/pl080.h>
#include "bench_pl080.h"
#include "dma/pl080.h"
#include "dma_suite.h"

#define BLOCK 4095u                 /* units of the longest block / 가장 긴 블록의 단위 수 */
#define LLIS  ((uint32_t)KW_CFG_PL080_LLI)

/* Registers, as offsets.
 * 레지스터를 오프셋으로 나타낸다. */
enum { TC_CLEAR = 0x008, ERR_CLEAR = 0x010, RAW_ERR = 0x018, ENBLD = 0x01C, CONF = 0x030, SYNC = 0x034 };
enum { SRC = 0x00, DST = 0x04, LLI = 0x08, CTL = 0x0C, CFG = 0x10 };
#define CH(n, reg) (0x100u + 0x20u * (n) + (reg))

#define HW_CFG ((const struct pl080_cfg *)DMA->cfg)
#define DATA   ((struct pl080_data *)DMA->data)
#define MEM    ((uint32_t)dma_bench_caps.mem_chan)
#define DEV    ((uint32_t)dma_bench_caps.dev_chan)

/* ---- the accesses of the driver ----
 * 드라이버의 접근 */
static struct access { uint32_t off, value; int is_write; } seen[256];
static uint32_t nseen;

static void note(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width;
    if (addr - KW_DT_DMA0_REG_BASE < KW_DT_DMA0_REG_SIZE && nseen < sizeof seen / sizeof seen[0])
        seen[nseen++] = (struct access){ (uint32_t)(addr - KW_DT_DMA0_REG_BASE), value, is_write };
}

static void watch(int on)
{
    if (on)
        nseen = 0u;
    kw_sim_watch(on ? note : NULL, NULL);
}

/* Place of the last access of this kind, -1: none.
 * 이 유형으로 마지막에 접근한 위치. 없으면 -1이다. */
static int last_of(uint32_t off, int is_write)
{
    int i = (int)nseen;

    while (--i >= 0)
        if (seen[i].off == off && seen[i].is_write == is_write)
            break;
    return i;
}

static int first_of(uint32_t off, int is_write)
{
    int i;

    for (i = 0; i < (int)nseen; i++)
        if (seen[i].off == off && seen[i].is_write == is_write)
            return i;
    return -1;
}

/* Every list item is free.
 * 모든 목록 항목이 비어 있다. */
static int pool_full(void)
{
#if KW_CFG_PL080_LLI > 0
    return DATA->lli_free == (1u << LLIS) - 1u;
#else
    return 1;
#endif
}

/* The bits of Control and LLI that say which bus master does it.
 * 어느 버스 마스터가 처리할지 지정하는 Control과 LLI의 비트 */
static uint32_t masters(uint32_t dir)
{
    uint32_t mem = HW_CFG->flags & PL080_F_MEM_M2 ? 1u : 0u, dev = HW_CFG->flags & PL080_F_PER_M2 ? 1u : 0u;

    return (dir == KW_DMA_DEV_TO_MEM ? dev : mem) << 24 | (dir == KW_DMA_MEM_TO_DEV ? dev : mem) << 25;
}

/* ---- P1: the words of a start and their order -------------------------------------------------------
 * P1. 시작할 때 쓰는 값과 순서 */
static void check_start(uint32_t chan, uint32_t dir, uint32_t len, uint32_t width, uint32_t burst, uint32_t control, uint32_t config)
{
    struct suite_bus b = map_both(len);
    const uint32_t want[9][3] = {
        { ENBLD, 0u, 0u }, { ENBLD, 0u, 0u }, { TC_CLEAR, 1u << chan, 1u }, { ERR_CLEAR, 1u << chan, 1u },
        { CH(chan, SRC), dir == KW_DMA_DEV_TO_MEM ? KW_DT_DMADEV0_REG_BASE : b.src, 1u },
        { CH(chan, DST), dir == KW_DMA_MEM_TO_DEV ? KW_DT_DMADEV0_REG_BASE : b.dst, 1u },
        { CH(chan, LLI), 0u, 1u }, { CH(chan, CTL), control | masters(dir), 1u }, { CH(chan, CFG), config, 1u },
    };
    uint32_t i;

    cb_clear();
    watch(1);
    dma_bench_step(0u);
    CHECK(launch(chan, dir, &b, width, burst, 0u) == KW_OK);
    watch(0);
    CHECK(nseen == 9u);
    for (i = 0; i < 9u; i++)
        CHECK(seen[i].off == want[i][0] && seen[i].value == want[i][1] && (uint32_t)seen[i].is_write == want[i][2]);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == len);
    unmap_both(&b);
}

static void test_words(void)
{
    const uint32_t req = dma_bench_caps.dev_req;

    fresh(0u, 0u);
    claim(MEM, 0u);
    CHECK(req == 3u && dma_bench_caps.dev_tx_req == 4u);
    check_start(MEM, KW_DMA_MEM_TO_MEM, 64u, 4u, 0u, 0x9C480010u, 0x0000C001u);
    claim(DEV, req);
    check_start(DEV, KW_DMA_DEV_TO_MEM, 100u, 1u, 1u, 0x98000064u, 0x0000D0C7u);
    check_start(DEV, KW_DMA_DEV_TO_MEM, 256u, 4u, 8u, 0x98492040u, 0x0000D0C7u);    /* burst code 2 on both sides
         * 양쪽 모두 버스트 코드 2 */
    finish();
    fresh(0u, 0u);
    claim(DEV, dma_bench_caps.dev_tx_req);
    check_start(DEV, KW_DMA_MEM_TO_DEV, 80u, 2u, 4u, 0x94249028u, 0x0000C909u);
    finish();
}

/* The burst of a copy is an upper limit, that of a peripheral is exact; a request line above 15 only counts with a peripheral.
 * 복사의 버스트 크기는 상한이고 주변 장치의 버스트 크기는 정확히 맞춰야 한다. 15를 넘는 요청 라인은 주변 장치가 있을 때만
 * 고려한다. */
static void test_burst_code(void)
{
    static const uint8_t want[][2] = { { 0, 0 }, { 1, 0 }, { 3, 0 }, { 4, 1 }, { 7, 1 }, { 8, 2 }, { 16, 3 }, { 33, 4 }, { 64, 5 },
                                       { 127, 5 }, { 128, 6 }, { 255, 6 } };
    struct suite_bus b;
    uint32_t i;

    fresh(0u, 0u);
    claim(MEM, 16u);
    b = map_both(64u);
    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
        CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 1u, want[i][0], 0u) == KW_OK);
        CHECK((pl080_hw.ch[MEM].ctrl >> 12 & 63u) == want[i][1] * 9u);
        dma_bench_run();
    }
    CHECK(cb.calls == i);
    CHECK(launch(MEM, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, 0u) == KW_EINVAL && launch(MEM, KW_DMA_MEM_TO_DEV, &b, 4u, 1u, 0u) == KW_EINVAL);
    CHECK(pool_full());
    unmap_both(&b);
    finish();
}

/* ---- P2, P3, P4, P7: chains of blocks ----------------------------------------------------------------
 * P2, P3, P4, P7. 블록 체인 */
/* A copy: how many blocks, and the units of all but the last.
 * 복사에 쓰는 블록 수와 마지막을 제외한 각 블록의 단위 수 */
static void copy_blocks(uint32_t units, uint32_t width, uint32_t burst, uint32_t blocks, uint32_t first)
{
    uint32_t items = pl080_model_get(&pl080_hw, PL080_COUNT_ITEMS);
    struct suite_bus b = map_both(units * width);

    cb_clear();
    dma_bench_step(0u);
    CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, width, burst, 0u) == KW_OK);
    CHECK(pl080_hw.ch[MEM].left == first && (pl080_hw.ch[MEM].ctrl >> 31) == (blocks == 1u) && (pl080_hw.ch[MEM].lli == 0u) == (blocks == 1u));
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK && pl080_model_get(&pl080_hw, PL080_COUNT_ITEMS) - items == blocks - 1u);
    CHECK(dma_bench_written() == b.len && pool_full());
    unmap_both(&b);
    CHECK(arrived(b.len, b.len + 64u));
}

static void test_chain(void)
{
    fresh(0u, 0u);
    claim(MEM, 0u);
    /* A single block is never cut: the tail of a burst does not matter here.
     * 단일 블록은 나누지 않는다. 여기서는 버스트의 나머지가 중요하지 않다. */
    copy_blocks(4093u, 4u, 4u, 1u, 4093u);
    copy_blocks(BLOCK, 4u, 4u, 1u, BLOCK);
    copy_blocks(3969u, 1u, 128u, 1u, 3969u);
#if KW_CFG_PL080_LLI >= 3
    {
        const uint32_t len = 3u * BLOCK + 5u, lm = HW_CFG->flags & PL080_F_LLI_M2 ? 1u : 0u;
        const uint32_t *item = DATA->lli;
        struct suite_bus b = map_both(len);
        uint32_t i;

        cb_clear();
        dma_bench_step(0u);
        CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 1u, 1u, 0u) == KW_OK);
        CHECK(pl080_hw.ch[MEM].src == b.src && pl080_hw.ch[MEM].left == BLOCK && (pl080_hw.ch[MEM].ctrl >> 31) == 0u);
        CHECK(pl080_hw.ch[MEM].lli == (DATA->lli_bus | lm));
        for (i = 0; i < 3u; i++) {
            CHECK(item[4u * i] == b.src + (i + 1u) * BLOCK && item[4u * i + 1u] == b.dst + (i + 1u) * BLOCK);
            CHECK(item[4u * i + 2u] == (i == 2u ? 0u : (DATA->lli_bus + 16u * (i + 1u)) | lm));
            CHECK(item[4u * i + 3u] == ((i == 2u ? 0x9C000005u : 0x1C000000u | BLOCK) | masters(KW_DMA_MEM_TO_MEM)));
        }
        dma_bench_run();
        CHECK(cb.calls == 1u && cb.status == KW_OK && pool_full());
        unmap_both(&b);
        CHECK(arrived(len, len + 64u));
    }
#endif
#if KW_CFG_PL080_LLI >= 2
    copy_blocks(10000u, 4u, 16u, 3u, 4080u);
    copy_blocks(4096u, 1u, 128u, 2u, 3968u);
    pl080_model_set(&pl080_hw, PL080_KNOB_TC_EVERY_BLOCK, 1u);      /* P7: two requests that mean nothing, one callback
         * P7. 의미 없는 요청 두 건에 콜백 한 번 */
    copy_blocks(3u * BLOCK, 1u, 1u, 3u, BLOCK);
#endif
    finish();
}

#if KW_CFG_PL080_LLI > 0
static void test_pool(void)
{
    const uint32_t len = LLIS * BLOCK + 1u;         /* takes every item / 모든 항목을 가져간다. */
    struct kw_dma_xfer x;
    struct suite_bus b;
    uint32_t items, before[5], left = 0u;

    fresh(0u, 0u);
    claim(MEM, 0u);
    claim(DEV, 0u);
    b = map_both(2u * KW_DMA_SIZE(len));
    dma_bench_step(0u);
    x = (struct kw_dma_xfer){ .src = b.src, .dst = b.dst, .len = len, .width = 1u };
    CHECK(kw_dma_start(DMA, MEM, &x) == KW_OK && DATA->lli_free == 0u);
    /* the second one finds none, and has touched nothing
     * 두 번째는 빈 항목을 찾지 못하고 아무것도 건드리지 않았다. */
    memcpy(before, &pl080_hw.ch[DEV], sizeof before);
    x.src += KW_DMA_SIZE(len);
    x.dst += KW_DMA_SIZE(len);
    x.len = BLOCK + 1u;
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    CHECK(kw_dma_start(DMA, DEV, &x) == KW_ENOMEM && DATA->lli_free == 0u && dma_bench_writes() == 0u);
    CHECK(memcmp(before, &pl080_hw.ch[DEV], sizeof before) == 0 && kw_dma_status(DMA, DEV, NULL) == KW_OK);
    x.len = BLOCK;                                  /* one that needs no item starts / 항목이 필요 없는 전송은 시작된다. */
    CHECK(kw_dma_start(DMA, DEV, &x) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 2u && pool_full());
    /* a stop gives the items back, once: the next chain on the other channel keeps its own
     * 정지하면 항목을 한 번만 반납한다. 다른 채널의 다음 체인은 자기 항목을 유지한다. */
    x.len = len;
    dma_bench_step(0u);
    CHECK(kw_dma_start(DMA, MEM, &x) == KW_OK && kw_dma_stop(DMA, MEM, &left) == KW_OK && left == len && pool_full());
    /* not before the hardware confirms: it may still fetch them, and must not find those of another transfer
     * 하드웨어가 확인한 후에만 반납한다. 아직 항목을 가져갈 수 있으므로 다른 전송의 항목을 보게 해서는 안 된다. */
    CHECK(kw_dma_start(DMA, MEM, &x) == KW_OK);
    dma_bench_stuck(1);
    left = 0x5A5Au;
    CHECK(kw_dma_stop(DMA, MEM, &left) == KW_ETIMEOUT && left == 0x5A5Au && DATA->lli_free == 0u);
    CHECK(kw_dma_start(DMA, DEV, &x) == KW_ENOMEM && DATA->lli_free == 0u);
    dma_bench_stuck(0);
    CHECK(kw_dma_stop(DMA, MEM, &left) == KW_OK && left == len && pool_full());
    CHECK(kw_dma_start(DMA, DEV, &x) == KW_OK && kw_dma_stop(DMA, MEM, NULL) == KW_OK && DATA->lli_free == 0u);
    items = pl080_model_get(&pl080_hw, PL080_COUNT_ITEMS);
    dma_bench_run();
    CHECK(cb.calls == 3u && pl080_model_get(&pl080_hw, PL080_COUNT_ITEMS) - items == LLIS && pool_full());
    /* an item that the controller cannot read ends the transfer like any bus error
     * 컨트롤러가 항목을 읽을 수 없으면 다른 버스 오류와 마찬가지로 전송이 끝난다. */
    cb_clear();
    dma_bench_fail(DATA->lli_bus, 16u);
    CHECK(kw_dma_start(DMA, MEM, &x) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_EIO && pool_full());
    dma_bench_fail(0u, 0u);
    unmap_both(&b);
    finish();
}
#endif

/* ---- P3, P12: a peripheral and more than one block ----------------------------------------------------
 * P3, P12. 주변 장치와 여러 블록 */
/* Feeds the peripheral until the transfer has ended or takes nothing more.
 * 전송이 끝나거나 더 이상 받지 않을 때까지 주변 장치에 데이터를 공급한다. */
static void feed_all(uint32_t units)
{
    static const uint8_t unit[4] = { 1, 2, 3, 4 };
    uint32_t n;

    do {
        dma_bench_run();
        for (n = 0u; units != 0u && dmadev_feed(&dma_bench_dev, unit, 1u) != 0u; n++)
            units--;
    } while (n != 0u);
}

/* Erratum 313733: single requests are served while whole bursts are owed. Slower, and nothing else.
 * 정오표 313733. 버스트 단위로 처리할 양이 남아 있어도 단일 요청을 처리한다. 속도만 느려진다. */
static void test_early_singles(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(DEV, dma_bench_caps.dev_req);
    pl080_model_set(&pl080_hw, PL080_KNOB_SREQ_EARLY, 1u);
    b = map_both(2000u);
    CHECK(launch(DEV, KW_DMA_DEV_TO_MEM, &b, 2u, 16u, 0u) == KW_OK);
    dmadev_shape(&dma_bench_dev, 2u, 32u, 16u);
    feed_all(7u);
    CHECK(cb.calls == 0u && dma_bench_written() == 14u);        /* a burst has never been there / 버스트가 한 번도 없었다. */
    feed_all(993u);
    CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == b.len);
    unmap_both(&b);
    finish();
}

#if KW_CFG_PL080_LLI >= 2
static void test_receive_blocks(void)
{
    const uint32_t units = 8192u;               /* three blocks: 4,080 + 4,080 + 32 / 블록 세 개로 4,080 + 4,080 + 32 */
    struct suite_bus b;

    fresh(0u, 0u);
    claim(DEV, dma_bench_caps.dev_req);
    b = map_both(units);
    CHECK(launch(DEV, KW_DMA_DEV_TO_MEM, &b, 1u, 16u, 0u) == KW_OK);
    dmadev_singles(&dma_bench_dev, 0);          /* every block has to consist of whole bursts
                                                 * 모든 블록이 온전한 버스트로 구성되어야 한다. */
    feed_all(units - DMADEV_DEPTH_MAX);
    CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == units);
    /* The peripheral has been told three times that the transfer is over: the manual says so, and a consumer has to know.
     * 주변 장치가 전송 종료 통지를 세 번 받았다. 설명서에 있는 동작이며 사용자도 알아야 한다. */
    CHECK(pl080_model_get(&pl080_hw, PL080_COUNT_TC_PULSES) == 3u);
    unmap_both(&b);
    finish();
}
#endif

/* ---- P8: how much is left ------------------------------------------------------------------------------
 * P8. 남은 전송량 */
static void residue(uint32_t units, uint32_t flags, uint32_t rounds)
{
    struct suite_bus b;
    uint32_t i, left, wrong = 0u, len;

    fresh(0u, 0u);
    claim(MEM, 0u);
    b = map_both(2u * units);
    len = b.len;
    dma_bench_step(0u);
    CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 2u, 1u, flags) == KW_OK);
    for (i = 0u; i < rounds * units; i++) {
        left = 0x5A5Au;
        CHECK(kw_dma_status(DMA, MEM, &left) == KW_DMA_BUSY);
        wrong += left != len - 2u * (i % units);
        dma_bench_step(1u);
    }
    CHECK(wrong == 0u);
    if (flags == 0u) {
        CHECK(cb.calls == 1u && kw_dma_status(DMA, MEM, &left) == KW_OK && left == 0u);
    } else {                                    /* a ring: stopped anywhere in its last block and in its first one
                                                 * 링의 마지막 블록과 첫 블록에서 임의의 위치에 정지한다. */
        CHECK(cb.calls == rounds && !pool_full());
        dma_bench_step(units - 3u);
        CHECK(kw_dma_stop(DMA, MEM, &left) == KW_OK && left == 6u && pool_full());
        CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 2u, 1u, flags) == KW_OK);
        dma_bench_step(units + 5u);
        CHECK(kw_dma_stop(DMA, MEM, &left) == KW_OK && left == len - 10u && pool_full() && cb.calls == rounds + 1u);
    }
    unmap_both(&b);
    finish();
}

#if KW_CFG_PL080_LLI >= 2
/* The controller goes on to the next block between two reads of kw_dma_status().
 * kw_dma_status()에서 두 번 읽는 사이에 컨트롤러가 다음 블록으로 넘어간다. */
static void two_units(void *arg)
{
    (void)arg;
    dma_bench_step(2u);
}

static void test_residue_race(void)
{
    struct suite_bus b;
    uint32_t n, at, left, len;

    for (at = BLOCK - 2u; at <= BLOCK; at++)
        for (n = 1u; n <= 4u; n++) {
            fresh(0u, 0u);
            claim(MEM, 0u);
            b = map_both(2u * BLOCK + 9u);
            len = b.len;
            dma_bench_step(0u);
            CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 1u, 1u, 0u) == KW_OK);
            dma_bench_step(at);
            kw_sim_at_access(n, two_units, NULL);
            CHECK(kw_dma_status(DMA, MEM, &left) == KW_DMA_BUSY && left <= len - at && left >= len - at - 2u);
            kw_sim_at_access(1u, NULL, NULL);
            dma_bench_run();
            unmap_both(&b);
            CHECK(cb.calls == 1u && arrived(len, len + 64u));
            finish();
        }
}
#endif

/* The unit that is on the bus when the stop comes is written; the count is only right when the channel is off.
 * 정지 요청이 왔을 때 버스에 있던 단위까지 쓴다. 채널이 꺼져야 개수가 정확하다. */
static void test_slow_stop(void)
{
    uint32_t delay, at, left, moved;
    struct suite_bus b;

    for (delay = 1u; delay <= 3u; delay++) {
        fresh(0u, 0u);
        claim(MEM, 0u);
        pl080_model_set(&pl080_hw, PL080_KNOB_DISABLE_DELAY, delay);
        for (at = 0u; at < 9u; at++) {
            b = map_both(64u);
            dma_bench_step(0u);
            CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
            dma_bench_step(at);
            CHECK(kw_dma_stop(DMA, MEM, &left) == KW_OK);
            moved = dma_bench_written();
            CHECK(left == 64u - moved && moved >= 4u * at && moved <= 4u * at + 4u);
            unmap_both(&b);
            CHECK(arrived(moved, 128u));
        }
        finish();
    }
}

/* ---- P9, P11: what the probe finds; the clock ------------------------------------------------------------
 * P9, P11. probe가 확인하는 상태와 클록 */
static void refused(uint32_t variant, int result)
{
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    dma_bench_reset(variant);
    CHECK(kw_dev_state(DMA) == KW_DEV_FAILED && kw_dev_error(DMA) == result && dma_bench_writes() == 0u);
    CHECK(!pl080_clock_on() && kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
}

static void test_identity(void)
{
    const int pl081 = HW_CFG->periph_id == 0x41081u;

    CHECK(HW_CFG->periph_id == 0x41080u || pl081);
    refused(PL080_BENCH_OTHER_PART, KW_ENODEV);
    refused(PL080_BENCH_16_CHANNELS, KW_ENODEV);
    if (HW_CFG->flags != 0u)
        refused(PL080_BENCH_ONE_MASTER, KW_EINVAL);
    fresh(PL080_BENCH_REVISION_0, 0u);
    CHECK(((struct kw_dma_ctlr *)DMA->data)->nchan == (pl081 ? 2u : KW_CFG_DMA_CHANNELS < 8 ? KW_CFG_DMA_CHANNELS : 8u));
    finish();
}

static void test_power(void)
{
    uint32_t n;

    fresh(0u, 0u);
    CHECK(pl080_clock_on() && pl080_hw.sync == 0xF0u && pl080_hw.config == 1u);
    CHECK(kw_pm_suspend() == KW_OK && !pl080_clock_on() && pl080_hw.config == 0u);
    /* While the controller was not ours: something has left channels running and requests pending.
     * 컨트롤러를 넘겨받기 전에 누군가 채널을 실행 중으로, 요청을 대기 중으로 남겼다. */
    pl080_hw.sync = 0u;
    pl080_hw.config = 1u;
    pl080_hw.raw_tc = pl080_hw.raw_err = (1u << pl080_hw.nchan) - 1u;
    for (n = 0u; n < pl080_hw.nchan; n++) {     /* also above the slots of this firmware: it would go on writing to memory
                                                 * 이 펌웨어의 slot 범위를 넘는 채널도 마찬가지다. 그대로 두면 메모리에 계속
                                                 * 쓴다. */
        pl080_hw.ch[n].on = 1u;
        pl080_hw.ch[n].cfg = 0xD001u;
    }
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(DMA) && pl080_clock_on());
    CHECK(pl080_hw.sync == 0xF0u && pl080_hw.config == 1u && (pl080_hw.raw_tc | pl080_hw.raw_err) == 0u);
    for (n = 0u; n < pl080_hw.nchan; n++)
        CHECK(!pl080_hw.ch[n].on);
    CHECK(dma_bench_line() == 0);
    finish();
    CHECK(!pl080_clock_on() && pl080_hw.config == 0u);              /* finish() has removed the driver
         * finish()가 드라이버를 제거했다. */

    /* the same with a channel that cannot be stopped: the controller is of no use, and must not have a buffer
     * 정지할 수 없는 채널로 같은 경우를 검사한다. 이 컨트롤러는 사용할 수 없고 버퍼도 받아서는 안 된다. */
    fresh(0u, 0u);
    CHECK(kw_pm_suspend() == KW_OK);
    pl080_hw.ch[1].on = 1u;
    pl080_hw.config = 1u;
    pl080_model_set(&pl080_hw, PL080_KNOB_DISABLE_DELAY, ~0u);
    CHECK(kw_pm_resume() != 0 && !kw_dev_is_ready(DMA) && kw_dev_error(DMA) == KW_EIO && !pl080_clock_on());
}

/* ---- P10: the other wiring ---------------------------------------------------------------------------------
 * P10. 다른 배선 */
static void test_wiring(void)
{
    uint32_t variant, lines[2] = { KW_DT_DMA0_IRQ, KW_DT_DMA0_IRQ_1 };
    struct suite_bus b;

    for (variant = 0u; variant <= PL080_BENCH_TWO_LINES; variant += PL080_BENCH_TWO_LINES) {
        fresh(variant, 0u);
        claim(MEM, 0u);
        b = map_both(64u);
        dma_bench_hold(1);
        CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
        dma_bench_run();
        CHECK(kw_sim_irq_level(lines[variant != 0u]) == 1 && kw_sim_irq_level(KW_DT_DMA0_IRQ_2) == 0);
        dma_bench_hold(0);
        CHECK(cb.calls == 1u && cb.in_handler == 1u && cb.status == KW_OK && dma_bench_line() == 0);
        dma_bench_fail(b.dst + 32u, 4u);
        CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
        dma_bench_run();
        CHECK(cb.calls == 2u && cb.in_handler == 2u && cb.status == KW_EIO && dma_bench_line() == 0);
        dma_bench_fail(0u, 0u);
        unmap_both(&b);
        CHECK(kw_irq_spurious == 0u);
        finish();
    }
}

/* ---- P13: the end of the last block comes in two steps -------------------------------------------------------
 * P13. 마지막 블록이 두 단계로 끝나는 경우 */
static struct kw_dma_xfer second;           /* a transfer on the other channel, which runs in the middle of a handler
                                             * 핸들러 실행 도중에 진행되는 다른 채널의 전송 */
static int second_ended;
static void end_second(void *arg)
{
    (void)arg;
    second_ended = 1;
    pl080_hw.ch[DEV].left = pl080_hw.ch[DEV].unread = 0u;       /* its last unit has just been written
                                                                 * 마지막 단위를 방금 썼다. */
    pl080_hw.raw_tc |= 1u << DEV;
    pl080_hw.ch[DEV].ended = 1u;
    pl080_hw.ch[DEV].wait = pl080_hw.knob[PL080_KNOB_TC_LEAD];
    if (pl080_hw.ch[DEV].wait == 0u)
        pl080_hw.ch[DEV].on = 0u;
}

static void test_two_steps(void)
{
    uint32_t lead, polled, units, n;
    struct suite_bus b;

    /* The handler needs seven accesses to the enabled bits: with a longer lead it finds the channel still on.
     * 핸들러는 활성화 비트에 일곱 번 접근해야 한다. 그보다 더 앞서면 채널이 아직 켜져 있다. */
    for (lead = 0u; lead <= 14u; lead++)
        for (polled = 0u; polled < 2u; polled++)
            for (units = 16u; units <= 2u * BLOCK + 7u && (units == 16u || LLIS >= 2u); units += 2u * BLOCK - 9u) {
                fresh(0u, 0u);
                claim(MEM, 0u);
                pl080_model_set(&pl080_hw, PL080_KNOB_TC_LEAD, lead);
                b = map_both(units);
                dma_bench_hold((int)polled);
                CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 1u, 1u, 0u) == KW_OK);
                CHECK(polled ? kw_dma_wait(DMA, MEM, 10000u) == KW_OK : (dma_bench_run(), 1));
                CHECK(cb.calls == 1u && cb.status == KW_OK && kw_dma_status(DMA, MEM, NULL) == KW_OK);
                CHECK(!pl080_hw.ch[MEM].on && pool_full() && dma_bench_line() == 0);
                unmap_both(&b);
                CHECK(arrived(units, units + 64u));
                finish();
            }

    /* It comes while the handler runs for another channel.
     * 다른 채널의 핸들러가 실행되는 동안 들어온다. */
    for (lead = 0u; lead <= 14u; lead++)
        for (n = 1u; n <= 16u; n++) {
            fresh(0u, 0u);
            claim(MEM, 0u);
            claim(DEV, 0u);
            pl080_model_set(&pl080_hw, PL080_KNOB_TC_LEAD, lead);
            b = map_both(128u);
            dma_bench_hold(1);
            second = (struct kw_dma_xfer){ .src = b.src + 64u, .dst = b.dst + 64u, .len = 64u, .width = 4u };
            CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &(struct suite_bus){ b.src, b.dst, 64u }, 4u, 1u, 0u) == KW_OK);
            dma_bench_run();
            dma_bench_step(0u);
            CHECK(kw_dma_start(DMA, DEV, &second) == KW_OK);
            second_ended = 0;
            kw_sim_at_access(n, end_second, NULL);
            dma_bench_hold(0);
            kw_sim_time_advance(1u);
            kw_sim_at_access(1u, NULL, NULL);
            if (!second_ended)                      /* that handler had fewer accesses / 그 핸들러의 접근 횟수는 더 적었다. */
                end_second(NULL);
            kw_sim_time_advance(1u);
            kw_sim_time_advance(1u);
            CHECK(cb.calls == 2u && cb.status == KW_OK && kw_dma_status(DMA, DEV, NULL) == KW_OK && !pl080_hw.ch[DEV].on);
            unmap_both(&b);
            finish();
        }
}

/* ---- P14, P15: the order in the stop and in the handler ---------------------------------------------------------
 * P14, P15. 정지할 때와 핸들러에서의 처리 순서 */
static void test_order(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM, 0u);
    b = map_both(64u);
    dma_bench_hold(1);
    dma_bench_fail(b.src, 4u);
    CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    watch(1);
    CHECK(kw_dma_stop(DMA, MEM, NULL) == KW_EIO);
    watch(0);
    CHECK(first_of(CH(MEM, CFG), 1) == 0 && first_of(ENBLD, 0) == 1 && first_of(RAW_ERR, 0) > last_of(ENBLD, 0));
    CHECK(first_of(TC_CLEAR, 1) > last_of(RAW_ERR, 0) && first_of(ERR_CLEAR, 1) > last_of(RAW_ERR, 0));
    dma_bench_fail(0u, 0u);

    CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    watch(1);
    CHECK(DMA->drv->isr(DMA) == 1 && cb.calls == 1u);
    watch(0);
    CHECK(first_of(ENBLD, 0) > last_of(TC_CLEAR, 1) && first_of(ENBLD, 0) > last_of(ERR_CLEAR, 1) && last_of(ERR_CLEAR, 1) >= 0);

    /* a request of a channel that nobody uses: cleared, and no work
     * 쓰지 않는 채널의 요청은 지우기만 하고 처리할 일은 없다. */
    pl080_hw.raw_tc = pl080_hw.raw_err = 1u << MEM;
    CHECK(DMA->drv->isr(DMA) == 1 && cb.calls == 1u);       /* once, for the interrupt of the transfer that the stop has ended
                                                             * 정지로 끝난 전송의 인터럽트에 대해 한 번만 실행한다. */
    pl080_hw.raw_tc = pl080_hw.raw_err = 1u << MEM;
    CHECK(DMA->drv->isr(DMA) == 0 && cb.calls == 1u && (pl080_hw.raw_tc | pl080_hw.raw_err) == 0u);
    unmap_both(&b);
    dma_bench_hold(0);
    finish();
}

/* Erratum 756021, where one read is not enough: a channel is started right behind another one, whose Configuration still held the
 * request lines of its last transfer. Those are bits of channels 1, 2, 6 and 7 in the register that says who is busy.
 * 정오표 756021. 한 번 읽어서는 부족한 경우다. 이전 채널의 Configuration에 마지막 전송의 요청 라인이 남은 상태에서 곧바로 다음
 * 채널을 시작한다. 해당 비트는 사용 중인 채널을 표시하는 레지스터에서 채널 1, 2, 6, 7에 해당한다. */
static void test_erratum(void)
{
    struct suite_bus b;
    struct kw_dma_xfer x;
    uint32_t chan;

    if (DEV == MEM)
        return;
    fresh(0u, 0u);
    claim(DEV, dma_bench_caps.dev_req);
    pl080_model_set(&pl080_hw, PL080_KNOB_ERRATUM_756021, 1u);
    for (chan = 0u; chan < dma_bench_caps.nchan; chan++) {
        if (chan == DEV)
            continue;
        if (kw_dma_status(DMA, chan, NULL) == KW_EINVAL)
            claim(chan, 0u);
        b = map_both(256u);
        CHECK(launch(DEV, KW_DMA_DEV_TO_MEM, &(struct suite_bus){ b.src, b.dst, 64u }, 4u, 1u, 0u) == KW_OK);
        dma_bench_run();                            /* it ends by itself: its request lines stay in the register
                                                     * 스스로 끝나며 요청 라인은 레지스터에 남는다. */
        CHECK(launch(DEV, KW_DMA_DEV_TO_MEM, &(struct suite_bus){ b.src, b.dst, 64u }, 4u, 1u, 0u) == KW_OK);
        x = (struct kw_dma_xfer){ .src = b.src, .dst = b.dst + 128u, .len = 64u, .width = 4u };
        CHECK(kw_dma_start(DMA, chan, &x) == KW_OK);
        dma_bench_run();
        CHECK(kw_dma_status(DMA, DEV, NULL) == KW_OK && kw_dma_status(DMA, chan, NULL) == KW_OK);
        unmap_both(&b);
    }
    CHECK(pl080_model_get(&pl080_hw, PL080_COUNT_CORRUPTED) != 0u);
    finish();
}

/* An error is reported while the channel still shows itself as on: the callback comes when it is off, and only then.
 * 채널이 아직 켜진 것으로 표시될 때 오류가 보고된다. 콜백은 채널이 꺼진 후에만 호출된다. */
static void test_error_while_on(void)
{
    uint32_t stuck, left = 0x5A5Au;
    struct suite_bus b;

    for (stuck = 0u; stuck < 3u; stuck++) {                 /* 2: the stop comes before the handler
                                                             * 2. 핸들러보다 정지가 먼저다. */
        fresh(0u, 0u);
        claim(MEM, 0u);
        b = map_both(64u);
        dma_bench_step(0u);
        CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
        dma_bench_stuck(stuck != 0u);
        dma_bench_hold(1);
        pl080_hw.raw_err |= 1u << MEM;
        CHECK(stuck == 2u || (DMA->drv->isr(DMA) == !stuck && cb.calls == !stuck));
        if (stuck) {
            CHECK(kw_dma_stop(DMA, MEM, &left) == KW_ETIMEOUT && left == 0x5A5Au && pl080_hw.ch[MEM].on);
            dma_bench_stuck(0);
            CHECK(kw_dma_stop(DMA, MEM, &left) == KW_EIO && left == 0x5A5Au);
        } else {
            CHECK(cb.status == KW_EIO && kw_dma_status(DMA, MEM, NULL) == KW_EIO);
        }
        CHECK(!pl080_hw.ch[MEM].on && pool_full());
        unmap_both(&b);
        dma_bench_hold(0);
        finish();
    }
}

/* ---- rings of this controller ---------------------------------------------------------------------------------------
 * 이 컨트롤러의 링 */
#if KW_CFG_DMA_CYCLIC
static void test_ring_items(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM, 0u);
    b = map_both(64u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    dma_bench_step(0u);
#if KW_CFG_PL080_LLI > 0
    CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    CHECK(DATA->lli_free == ((1u << LLIS) - 1u & ~1u) && (pl080_hw.ch[MEM].lli & ~3u) == DATA->lli_bus);
    CHECK(DATA->lli[2] == pl080_hw.ch[MEM].lli && DATA->lli[3] == (0x9C480010u | masters(KW_DMA_MEM_TO_MEM)));
    dma_bench_step(16u);                                        /* a round leaves the items where they are
                                                                 * 한 바퀴 돌아도 항목은 그대로다. */
    CHECK(cb.calls == 1u && kw_dma_status(DMA, MEM, NULL) == KW_DMA_BUSY && DATA->lli_free == ((1u << LLIS) - 1u & ~1u));
    CHECK(kw_dma_stop(DMA, MEM, NULL) == KW_OK && pool_full());
#else
    CHECK(launch(MEM, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_ENOMEM && dma_bench_writes() == 0u);
    CHECK(kw_dma_status(DMA, MEM, NULL) == KW_OK);
#endif
    unmap_both(&b);
    finish();
}
#endif

void dma_bench_extra(void)
{
#if defined(PL080_BENCH_ERRATA)
    /* the common cases have met what they were run for
     * 공통 테스트가 검사하려던 조건을 만났다. */
    CHECK(pl080_bench_corrupted + pl080_model_get(&pl080_hw, PL080_COUNT_CORRUPTED) != 0u);
#endif
    pl080_bench_knobs = (struct pl080_bench_knobs){ 0u, 0u, 0u, 0u };
    test_words();
    test_burst_code();
    test_chain();
#if KW_CFG_PL080_LLI > 0
    test_pool();
#endif
    test_early_singles();
    residue(BLOCK, 0u, 1u);
#if KW_CFG_PL080_LLI >= 2
    test_receive_blocks();
    residue(2u * BLOCK + 77u, 0u, 1u);
    test_residue_race();
#if KW_CFG_DMA_CYCLIC
    residue(BLOCK + 77u, KW_DMA_F_CYCLIC, 2u);
#endif
#endif
    test_failed_resume_remove();
    test_slow_stop();
    test_identity();
    test_power();
    test_wiring();
    test_two_steps();
    test_order();
    test_erratum();
    test_error_while_on();
#if KW_CFG_DMA_CYCLIC
    test_ring_items();
#endif
}
