/* The memory side of a transfer: a bus master reaches nothing but the RAMs of the chip, never the code of the running firmware,
 * and nothing that was not mapped for it. Two layers, each tested alone and together: kw_dma_map(), and the last check of
 * kw_dma_start() (kw/guard.h, kw_sweep.h). On the synthetic controller; one host thread, virtual time.
 * 전송의 메모리 쪽을 검사한다. 버스 마스터는 칩의 RAM 중 매핑해 준 영역에만 접근할 수 있고 실행 중인 펌웨어 코드에는 접근할 수
 * 없다. kw_dma_map()과 kw_dma_start()의 최종 검사(kw/guard.h, kw_sweep.h)를 각각 따로, 또 함께 테스트한다. 모의 컨트롤러와
 * 호스트 스레드 하나, 가상 시간을 쓴다. */
#include <kw/dma_map.h>
#include <kw/guard.h>
#include "kw_sweep.h"
#include "dma_bench.h"
#include "devicetree_generated.h"
#include "kw_stub_kernel.h"
#include <kw/drivers/dma.h>

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DMA  (&kw_dev_dma0)
#define CHAN ((uint32_t)dma_bench_caps.mem_chan)
#define UNIT KW_DMA_ALIGN

/* The memory of the chip:  0 nothing  4K RAM A  12K RAM B, right behind it  14K code  16K rest of B  20K nothing  24K
 * 칩 메모리 배치. 0 미사용, 4K RAM A, 12K 바로 이어지는 RAM B, 14K 코드, 16K B의 나머지, 20K 미사용, 24K 끝 */
#define K 1024u
static struct { uint8_t arena[24u * K], gap[4u * K], peer[8u * K]; } mem __attribute__((aligned(4096)));
#define arena mem.arena
#define peer  mem.peer                          /* RAM C: the other side of every copy / RAM C는 모든 복사의 상대편이다. */
static uint8_t should[sizeof arena];
static struct kw_sim_ram rams[3];
static struct kw_sweep_medium medium = { arena, should, sizeof arena, NULL, 0, 0 };

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
static void forget(void)                        /* as after a reset / 리셋 직후처럼 */
{
#if KW_CFG_STORAGE_GUARD_LATCH
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
#endif
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}

static void fresh(void)
{
    uint32_t i;

    for (i = 0; i < sizeof arena; i++)
        arena[i] = (uint8_t)(i * 7u + (i >> 8));
    for (i = 0; i < sizeof peer; i++)
        peer[i] = (uint8_t)(i * 31u + 5u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    dma_bench_reset(0u);
    kw_stub_reset();
    kw_stub_start();
    rams[0] = (struct kw_sim_ram){ (uintptr_t)arena + 4u * K, 8u * K };
    rams[1] = (struct kw_sim_ram){ (uintptr_t)arena + 12u * K, 8u * K };
    rams[2] = (struct kw_sim_ram){ (uintptr_t)peer, sizeof peer };
    kw_sim_dma_ram(rams, 3u);
    kw_sim_dma_code(arena + 14u * K, arena + 16u * K);
    CHECK(kw_dma_request(DMA, CHAN, 0u, NULL, NULL) == KW_OK);
    forget();
    kw_sweep_begin(&medium);
}
static void finish(void)
{
    CHECK(kw_dma_release(DMA, CHAN) == KW_OK && kw_sim_dma_live() == 0u && kw_sim_violations == 0u);
}

/* What the picture above says, with 64-bit numbers.
 * 위 그림을 64비트 수로 나타낸다. */
static int allowed(uint64_t at, uint64_t len, uint32_t dir)
{
    const int in_a = at >= 4u * K && at + len <= 12u * K, in_b = at >= 12u * K && at + len <= 20u * K;
    const int code = at < 16u * K && at + len > 14u * K;

    return (at | len) % UNIT == 0u && len != 0u && (in_a || in_b) && !(code && KW_CFG_STORAGE_GUARD_BUF && (dir & KW_DMA_FROM_DEVICE));
}

/* A copy between arena[at..] and peer. 1: the answer was right, and nothing else has happened.
 * arena[at..]와 peer 사이에서 복사한다. 결과가 맞고 다른 변화가 없으면 1이다. */
static int request(uint32_t at, uint32_t len, enum kw_dma_dir dir)
{
    struct kw_dma_xfer x = { .len = len, .width = 4u };
    const enum kw_dma_dir back = dir == KW_DMA_TO_DEVICE ? KW_DMA_FROM_DEVICE : KW_DMA_TO_DEVICE;
    const int good = allowed(at, len, dir);
    uint32_t bus, other;
    int r;

    if (KW_SWEEP_MUTANT != 0 && (uint64_t)at + len > sizeof arena)
        return 1;                               /* the simulated bus itself would copy other memory of the program
                                                 * 모의 버스 자체가 프로그램의 다른 메모리를 복사하게 된다. */
    if (len > sizeof peer && KW_SWEEP_MUTANT != 0)
        return 1;
    r = kw_dma_map(arena + at, len, dir, &bus);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "map", at, len, dir, 1) && !good && r == KW_EINVAL;
    if (kw_dma_map(peer, len, back, &other) != KW_OK) {
        kw_dma_unmap(arena + at, len, dir, bus);
        return 0;
    }
    x.src = dir == KW_DMA_TO_DEVICE ? bus : other;
    x.dst = dir == KW_DMA_TO_DEVICE ? other : bus;
    r = kw_dma_start(DMA, CHAN, &x);
    if (r == KW_OK) {
        dma_bench_run();
        r = kw_dma_stop(DMA, CHAN, NULL);
    }
    kw_dma_unmap(peer, len, back, other);
    kw_dma_unmap(arena + at, len, dir, bus);
    if (r != KW_OK)
        return kw_sweep_refused(&medium, "start", at, len, dir, 1) && 0;        /* what is mapped can be used
             * 매핑한 영역은 사용할 수 있다. */
    if (!good) {
        kw_sweep_harm++;                        /* read or written, it was no memory for a device
                                                 * 읽든 쓰든 장치가 쓸 수 있는 메모리가 아니었다. */
        (void)kw_sweep_accepted(&medium, "copy", at, len, dir, 1);
        return 0;
    }
    if (dir != KW_DMA_TO_DEVICE)
        memcpy(should + at, peer, len);
    r = memcmp(peer, arena + at, len) == 0;
    return kw_sweep_accepted(&medium, "copy", at, len, dir, 1) && r;
}

static void test_sweep(void)
{
    static const uint8_t edges[] = { 0, 4, 12, 14, 16, 20, 24 };
    static struct kw_sweep_set at, len;
    uint32_t i, j, dir, bad = 0;

    fresh();
    at.n = len.n = 0;
    for (i = 0; i < sizeof edges; i++) {
        kw_sweep_add(&at, edges[i] * K);
        if (i != 0u) {
            kw_sweep_add(&at, edges[i] * K - UNIT);
            kw_sweep_add(&at, edges[i] * K - 1u);
            kw_sweep_add(&at, edges[i] * K - 512u);
        }
        kw_sweep_add(&at, edges[i] * K + UNIT);
        kw_sweep_add(&at, edges[i] * K + 2u);
    }
    kw_sweep_edges(&len, 8u * K, UNIT);
    kw_sweep_add(&len, 2u * UNIT);
    kw_sweep_add(&len, 512u - UNIT);
    kw_sweep_add(&len, 512u + UNIT);
    for (i = 0; i < at.n; i++)
        kw_sweep_add(&len, 0u - at.v[i]);       /* the sum is 2^32 / 합은 2^32이다. */
    for (i = 0; i < at.n; i++)
        for (j = 0; j < len.n; j++)
            for (dir = KW_DMA_TO_DEVICE; dir <= KW_DMA_BIDIRECTIONAL; dir++)
                bad += !request(at.v[i], len.v[j], (enum kw_dma_dir)dir);
    CHECK(bad == 0u && trip().trips == 0u && kw_guard_seen[KW_GUARD_DMA_M3] == 0u);
    finish();
}

/* A buffer whose end lies behind the end of the address space, and no buffer rule at all: then all host memory is RAM.
 * 주소 공간 밖에서 끝나는 버퍼와 버퍼 규칙이 전혀 없는 경우를 검사한다. 규칙이 없으면 호스트 메모리 전체가 RAM이다. */
static void test_ends(void)
{
    uint32_t bus = 7u, i;

    fresh();
    if (KW_SWEEP_MUTANT == 0) {
        for (i = 0; i < 2u; i++) {
            CHECK(kw_dma_map((void *)(UINTPTR_MAX - 2u * UNIT + 1u), 3u * UNIT, KW_DMA_TO_DEVICE, &bus) == KW_EINVAL && bus == 7u);
            CHECK(kw_dma_map((void *)(UINTPTR_MAX - UNIT + 1u), 0u - UNIT, KW_DMA_FROM_DEVICE, &bus) == KW_EINVAL && bus == 7u);
            kw_sim_dma_ram(NULL, 0u);
        }
        CHECK(kw_dma_map(arena, UNIT, KW_DMA_FROM_DEVICE, &bus) == KW_OK);
        kw_dma_unmap(arena, UNIT, KW_DMA_FROM_DEVICE, bus);
        CHECK((kw_dma_map(arena + 14u * K, UNIT, KW_DMA_FROM_DEVICE, &bus) == KW_EINVAL) == KW_CFG_STORAGE_GUARD_BUF);
        if (!KW_CFG_STORAGE_GUARD_BUF)
            kw_dma_unmap(arena + 14u * K, UNIT, KW_DMA_FROM_DEVICE, bus);
    }
    finish();
}

/* The last check alone: addresses that nobody got from kw_dma_map(). The controller moves nothing, so that a missing check is
 * seen by the answer.
 * kw_dma_map()에서 얻지 않은 주소로 최종 검사만 테스트한다. 컨트롤러는 데이터를 옮기지 않으므로 반환값으로 검사 누락을
 * 확인한다. */
static void issue(uint32_t src, uint32_t dst, uint32_t len, uint32_t flags, int good, uint32_t start, uint32_t count)
{
    const struct kw_dma_xfer x = { .src = src, .dst = dst, .len = len, .width = 4u, .flags = (uint8_t)flags };
    int r;

    (void)start; (void)count;                   /* without a record / 기록 없음 */
    forget();
    dma_bench_step(0u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    r = kw_dma_start(DMA, CHAN, &x);
    if (good) {
        CHECK(r == KW_OK && trip().trips == 0u);
    } else {
        CHECK(r == KW_EGUARD && kw_guard_seen[KW_GUARD_DMA_M3] == 1u);
        CHECK(dma_bench_accesses() == 0u && kw_dma_status(DMA, CHAN, NULL) == KW_OK);       /* no register was touched
             * 레지스터에 전혀 접근하지 않았다. */
#if KW_CFG_STORAGE_GUARD > 1
        CHECK(trip().trips == 1u && trip().site == KW_GUARD_SITE_DMA && trip().start == start && trip().count == count);
        CHECK(kw_guard_latched() == KW_CFG_STORAGE_GUARD_LATCH);
#endif
    }
    if (r == KW_OK)
        CHECK(kw_dma_stop(DMA, CHAN, NULL) == KW_OK);
}

static void test_issue(void)
{
    const uint32_t len = 2u * K;
    static struct kw_sweep_set offs, lens;
    uint32_t src, dst, both, i, j;

    fresh();
    CHECK(kw_dma_map(peer, len, KW_DMA_TO_DEVICE, &src) == KW_OK && kw_dma_map(arena + 4u * K, len, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
    CHECK(kw_dma_map(peer + len, len, KW_DMA_BIDIRECTIONAL, &both) == KW_OK);
    kw_sweep_edges(&offs, len, 4u);
    kw_sweep_edges(&lens, len, 4u);
    for (i = 0; i < offs.n; i++)
        for (j = 0; j < lens.n; j++) {
            const uint32_t off = offs.v[i], n = lens.v[j];

            if ((off | n) % 4u != 0u || n == 0u || (uint64_t)src + off + n > 1ull << 32 || (uint64_t)dst + off + n > 1ull << 32)
                continue;                       /* KW_EINVAL, in the common suite / 공통 테스트에서 KW_EINVAL을 검사한다. */
            issue(src + off, both, n < len ? n : 4u, 0u, kw_sweep_in(off, n < len ? n : 4u, len), src + off, n < len ? n : 4u);
            issue(both, dst + off, n < len ? n : 4u, 0u, kw_sweep_in(off, n < len ? n : 4u, len), dst + off, n < len ? n : 4u);
            issue(src + off, dst, n, KW_DMA_F_DST_FIXED, kw_sweep_in(off, n, len), src + off, n);
            issue(src, dst + off, n, KW_DMA_F_SRC_FIXED, kw_sweep_in(off, n, len), dst + off, n);
        }
    issue(dst, both, 64u, 0u, 0, dst, 64u);                     /* mapped, but for the other direction
                                                                 * 매핑했지만 방향이 반대다. */
    issue(both, src, 64u, 0u, 0, src, 64u);
    issue(src + len, dst, 64u, KW_DMA_F_SRC_FIXED, 0, src + len, 4u);                       /* a side of one unit
         * 한쪽의 크기가 한 단위다. */
    issue(src, dst + len - 4u, 64u, KW_DMA_F_DST_FIXED, 1, 0u, 0u);
    issue((uint32_t)KW_DT_DMADEV0_REG_BASE, dst, 64u, 0u, 0, (uint32_t)KW_DT_DMADEV0_REG_BASE, 64u);     /* registers are no memory
         * 레지스터는 메모리가 아니다. */
    kw_dma_unmap(arena + 4u * K, len, KW_DMA_FROM_DEVICE, dst);
    issue(src, dst, 64u, 0u, 0, dst, 64u);                      /* it is the CPU's again / 다시 CPU 소유다. */
    /* a side with a peripheral is not asked about memory; the other one is
     * 주변 장치 쪽은 메모리를 검사하지 않고 반대쪽만 검사한다. */
    CHECK(kw_dma_start(DMA, CHAN, &(struct kw_dma_xfer){ .src = src, .dst = KW_DT_DMADEV0_REG_BASE + DMADEV_DATA, .len = 64u, .width = 4u,
                                                         .burst = 1u, .dir = KW_DMA_MEM_TO_DEV }) == KW_OK);
    CHECK(kw_dma_stop(DMA, CHAN, NULL) == KW_OK);
    forget();
    CHECK(kw_dma_start(DMA, CHAN, &(struct kw_dma_xfer){ .src = KW_DT_DMADEV0_REG_BASE + DMADEV_DATA, .dst = dst, .len = 64u, .width = 4u,
                                                         .burst = 1u, .dir = KW_DMA_DEV_TO_MEM }) == KW_EGUARD);
    if (kw_dma_status(DMA, CHAN, NULL) == KW_DMA_BUSY)          /* a control / 대조군 */
        CHECK(kw_dma_stop(DMA, CHAN, NULL) == KW_OK);
    kw_dma_unmap(peer, len, KW_DMA_TO_DEVICE, src);
    kw_dma_unmap(peer + len, len, KW_DMA_BIDIRECTIONAL, both);
    finish();
}

int main(void)
{
    test_sweep();
    test_ends();
    test_issue();
    kw_sweep_verdict();
    printf("1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
