/* What every DMA controller must do behind the interface of its class: the common cases, run unchanged on each of them. See
 * dma_bench.h. One host thread and virtual time: every run is the same.
 * 모든 DMA 컨트롤러가 클래스 인터페이스를 통해 지켜야 할 공통 동작이다. 각 컨트롤러에서 같은 테스트를 그대로
 * 실행한다(dma_bench.h 참고). 호스트 스레드 하나와 가상 시간을 써서 실행 결과가 매번 같다. */
#include <stdio.h>
#include <string.h>
#include <kw/drv_arch.h>
#include "dma_suite.h"
#include "dmatest.h"

static int checks, failures;
static const char *running = "";
void suite_check(int ok, const char *file, int line, const char *what)
{
    checks++;
    if (ok)
        return;
    failures++;
    printf("  FAIL %s:%d: %s: %s\n", file, line, running, what);
    if (kw_sim_violations != 0u)
        printf("       last violation: %s\n", kw_sim_last_violation());
}

/* Aligned for the widest unit as well, which is more than kw_dma_map() asks for without a data cache.
 * 가장 넓은 단위에 맞춰 정렬한다. 데이터 캐시가 없을 때 kw_dma_map()이 요구하는 것보다 엄격하다. */
uint8_t src[SUITE_BYTES + 128u] __attribute__((aligned(32)));
uint8_t dst[SUITE_BYTES + 128u] __attribute__((aligned(32)));
struct suite_cb cb;
static uint32_t claimed;            /* channels of claim() / claim()에서 확보하는 채널 */
static uint32_t own_maps;           /* mappings that the driver of the controller keeps while it is bound
                                     * 컨트롤러 드라이버가 연결된 동안 유지하는 매핑 */

#define MEM_CHAN ((uint32_t)dma_bench_caps.mem_chan)
#define DEV_CHAN ((uint32_t)dma_bench_caps.dev_chan)

static void done(void *arg, int status)
{
    CHECK(arg == &cb);
    cb.calls++;
    cb.in_handler += kw_is_in_isr() != 0;
    cb.status = status;
}

void cb_clear(void) { memset(&cb, 0, sizeof cb); }

void fresh(uint32_t variant, uint32_t claims)
{
    dmatest_claims = claims;
    dmatest_blind = 0;
    claimed = 0u;
    cb_clear();
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    dma_bench_reset(variant);
    kw_stub_reset();
    kw_stub_start();
    kw_irq_spurious = 0u;
    own_maps = kw_sim_dma_live();
    CHECK(kw_dev_is_ready(DMA));
}

void finish(void)
{
    uint32_t i;

    for (i = 0; i < 32u; i++)
        if (claimed >> i & 1u)
            CHECK(kw_dma_release(DMA, i) == KW_OK);
    if (kw_dev_is_ready(&kw_dev_dmatest0))
        kw_dev_dmatest0.drv->remove(&kw_dev_dmatest0);
    CHECK(DMA->state->refs == 0u);
    dma_bench_hold(1);
    DMA->drv->remove(DMA);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    CHECK(dmadev_count(&dma_bench_dev, DMADEV_UNPACED) == 0u);
}

void claim(uint32_t chan, uint32_t req)
{
    cb_clear();
    CHECK(kw_dma_request(DMA, chan, req, done, &cb) == KW_OK);
    claimed |= 1u << chan;
}

/* Of finish(): the test has given the channel back itself.
 * finish()용. 테스트가 이미 직접 채널을 반납했다. */
static void unclaim(uint32_t chan) { claimed &= ~(1u << chan); }

struct suite_bus map_both(uint32_t len)
{
    struct suite_bus b = { 0, 0, len };
    uint32_t i, size = KW_DMA_SIZE(len);

    for (i = 0; i < size; i++)
        src[i] = (uint8_t)(i * 7u + (i >> 8) * 13u + (i >> 16) + 1u);
    memset(dst, EMPTY, size + 64u);
    CHECK(kw_dma_map(src, size, KW_DMA_TO_DEVICE, &b.src) == KW_OK);
    CHECK(kw_dma_map(dst, size, KW_DMA_FROM_DEVICE, &b.dst) == KW_OK);
    return b;
}

void unmap_both(const struct suite_bus *b)
{
    kw_dma_unmap(src, KW_DMA_SIZE(b->len), KW_DMA_TO_DEVICE, b->src);
    kw_dma_unmap(dst, KW_DMA_SIZE(b->len), KW_DMA_FROM_DEVICE, b->dst);
}

int arrived(uint32_t len, uint32_t size)
{
    uint32_t i;

    for (i = len; i < size; i++)
        if (dst[i] != EMPTY)
            return 0;
    return memcmp(src, dst, len) == 0;
}

int launch(uint32_t chan, uint32_t dir, const struct suite_bus *b, uint32_t width, uint32_t burst, uint32_t flags)
{
    struct kw_dma_xfer x = {
        .src = dir == KW_DMA_DEV_TO_MEM ? KW_DT_DMADEV0_REG_BASE + DMADEV_DATA : b->src,
        .dst = dir == KW_DMA_MEM_TO_DEV ? KW_DT_DMADEV0_REG_BASE + DMADEV_DATA : b->dst,
        .len = b->len, .dir = (uint8_t)dir, .width = (uint8_t)width, .burst = (uint8_t)burst, .flags = (uint8_t)flags,
    };

    if (dir != KW_DMA_MEM_TO_MEM) {
        dmadev_shape(&dma_bench_dev, width, DMADEV_DEPTH_MAX, burst != 0u ? burst : 1u);
        dmadev_requests(&dma_bench_dev, dir == KW_DMA_DEV_TO_MEM, dir == KW_DMA_MEM_TO_DEV);
        if (dir == KW_DMA_DEV_TO_MEM)
            (void)dmadev_feed(&dma_bench_dev, src, b->len / width);
    }
    dma_bench_mark();
    return kw_dma_start(DMA, chan, &x);
}

/* 1: a stop has left `left` bytes of len, and `moved` have arrived. Never fewer than it says, and what may be more depends on
 * the controller. "Nothing is left" is no estimate.
 * 1이면 len 중 `left`바이트를 남기고 정지했으며 `moved`바이트가 도착했다. 보고한 양보다 적게 도착하지는 않는다. 얼마나 더
 * 도착할 수 있는지는 컨트롤러마다 다르다. 남은 양이 없다는 결과는 정확해야 한다. */
static int residue_ok(uint32_t dir, uint32_t len, uint32_t left, uint32_t moved)
{
    uint32_t over = 4u * (dir == KW_DMA_MEM_TO_MEM ? dma_bench_caps.over_on_copy : dma_bench_caps.over_on_stop);

    return left <= len && len - left <= moved && moved <= len - left + over && (left != 0u || moved == len);
}

/* The request for a direction.
 * 해당 방향의 요청 */
static uint32_t req_of(uint32_t dir)
{
    return dir == KW_DMA_MEM_TO_DEV ? dma_bench_caps.dev_tx_req : dma_bench_caps.dev_req;
}

/* A whole transfer that nobody disturbs still works on the channel.
 * 아무도 방해하지 않는 전체 전송은 여전히 이 채널에서 동작한다. */
static void works(uint32_t chan, uint32_t dir)
{
    uint32_t left = 1u, burst = kw_dma_burst(DMA, 4u, 4u);
    struct suite_bus b = map_both(128u);

    cb_clear();
    CHECK(launch(chan, dir, &b, 4u, burst, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK);
    CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left == 0u && dma_bench_written() == 128u);
    unmap_both(&b);
    if (dir == KW_DMA_MEM_TO_DEV)
        CHECK(dmadev_drain(&dma_bench_dev, dst, 32u) == 32u);
    CHECK(arrived(128u, 192u));
    cb_clear();
}

/* ---- C1: channels are claimed and given back ------------------------------------------------------------
 * C1. 채널 확보와 반납 */
static void test_claim(void)
{
    static const struct kw_dma_xfer x = { .src = 0x80000000u, .dst = 0x81000000u, .len = 4u, .width = 4u };
    uint32_t left = 0x5A5Au, n, chan;

    fresh(0u, 0u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);            /* counts from here / 여기부터 센다. */
    CHECK(kw_dma_start(DMA, MEM_CHAN, &x) == KW_EINVAL && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_EINVAL);
    CHECK(kw_dma_stop(DMA, MEM_CHAN, &left) == KW_EINVAL && left == 0x5A5Au && kw_dma_release(DMA, MEM_CHAN) == KW_EINVAL);
    CHECK(DMA->state->refs == 0u);
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, done, &cb) == KW_OK && DMA->state->refs == 1u);
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, done, &cb) == KW_EBUSY && DMA->state->refs == 1u);
    CHECK(kw_dma_status(DMA, MEM_CHAN, &left) == KW_OK && left == 0u);
    CHECK(kw_dma_release(DMA, MEM_CHAN) == KW_OK && kw_dma_release(DMA, MEM_CHAN) == KW_EINVAL && DMA->state->refs == 0u);
    n = dma_bench_caps.nchan;
    CHECK(kw_dma_request(DMA, n, 0u, done, &cb) == KW_EINVAL && kw_dma_request(DMA, 0xFFFFFFFFu, 0u, done, &cb) == KW_EINVAL);
    CHECK(kw_dma_start(DMA, n, &x) == KW_EINVAL && kw_dma_stop(DMA, n, NULL) == KW_EINVAL);
    CHECK(kw_dma_status(DMA, 0xFFFFFFFFu, NULL) == KW_EINVAL && kw_dma_release(DMA, n) == KW_EINVAL);
    CHECK(kw_dma_request(DMA, MEM_CHAN, 256u, done, &cb) == KW_EINVAL && DMA->state->refs == 0u);
    for (chan = 0u; chan < n; chan++)
        claim(chan, 0u);
    CHECK(DMA->state->refs == n && dma_bench_accesses() == 0u && cb.calls == 0u);
    finish();
}

/* ---- C2, C3: copies -------------------------------------------------------------------------------------
 * C2, C3. 복사 */
static void test_copy(void)
{
    struct suite_bus b;
    uint32_t left = 1u;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    b = map_both(256u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(kw_dma_start(DMA, MEM_CHAN, &(struct kw_dma_xfer){ .src = b.src, .dst = b.dst, .len = 4u, .width = 4u }) == KW_EBUSY);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.in_handler == 1u && cb.status == KW_OK);
    CHECK(kw_dma_status(DMA, MEM_CHAN, &left) == KW_OK && left == 0u);
    left = 1u;
    CHECK(kw_dma_stop(DMA, MEM_CHAN, &left) == KW_OK && left == 0u && cb.calls == 1u);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));

    /* it has ended, but its handler has not run yet: the channel is still busy, also when the hardware is not
     * 전송은 끝났지만 핸들러가 아직 실행되지 않았다. 하드웨어가 쉬고 있어도 채널은 계속 사용 중이다. */
    b = map_both(64u);
    cb_clear();
    dma_bench_hold(1);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_EBUSY);
    left = 1u;
    CHECK(kw_dma_status(DMA, MEM_CHAN, &left) == KW_DMA_BUSY && left == 0u && cb.calls == 0u);
    dma_bench_hold(0);
    CHECK(cb.calls == 1u && cb.status == KW_OK && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
    unmap_both(&b);

    /* a source or a destination that does not advance: the first unit everywhere, the last unit in one place
     * 원본 주소 고정이면 모든 위치에 첫 단위를 쓴다. 목적지 주소 고정이면 한 위치에 마지막 단위가 남는다. */
    b = map_both(64u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, KW_DMA_F_SRC_FIXED) == KW_OK);
    dma_bench_run();
    unmap_both(&b);
    CHECK(cb.calls == 2u && memcmp(dst, src, 4u) == 0 && memcmp(dst + 4, dst, 60u) == 0);
    b = map_both(64u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, KW_DMA_F_DST_FIXED) == KW_OK);
    dma_bench_run();
    unmap_both(&b);
    CHECK(cb.calls == 3u && memcmp(dst, src + 60, 4u) == 0 && dst[4] == EMPTY && dst[63] == EMPTY);
    finish();
}

static void test_lengths(void)
{
    static const uint32_t units[] = { 1u, 2u, 3u, 4095u, 4096u, 65536u, 70000u };
    uint32_t width, i, max;
    struct suite_bus b;
    int r;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    max = dma_bench_caps.max_units;
    for (width = 1u; width <= 8u; width *= 2u)
        for (i = 0; i < sizeof units / sizeof units[0]; i++) {
            cb_clear();
            b = map_both(units[i] * width);
            dma_bench_fault(DMA_FAULT_NONE, 0u);
            r = launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, width, 1u, 0u);
            if (width > dma_bench_caps.max_width || (max != 0u && units[i] > max)) {
                CHECK(r == (width > dma_bench_caps.max_width ? KW_EINVAL : KW_ENOMEM) && dma_bench_writes() == 0u);
                CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
                unmap_both(&b);
                continue;
            }
            dma_bench_run();
            CHECK(r == KW_OK && cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == b.len);
            unmap_both(&b);
            CHECK(arrived(b.len, b.len + 64u));
        }
    finish();
}

/* ---- C4: what a start refuses ---------------------------------------------------------------------------
 * C4. 시작할 때 거부하는 조건 */
static void test_arguments(void)
{
    struct suite_bus b;
    struct kw_dma_xfer good, x;
    uint32_t v;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    claim(DEV_CHAN, dma_bench_caps.dev_req);
    b = map_both(1024u);
    good = (struct kw_dma_xfer){ .src = b.src, .dst = b.dst, .len = 64u, .width = 4u };
    dma_bench_fault(DMA_FAULT_NONE, 0u);
#define REFUSED(result, ...) \
    (x = good, __VA_ARGS__, kw_dma_start(DMA, x.dir == KW_DMA_MEM_TO_MEM ? MEM_CHAN : DEV_CHAN, &x) == (result))
#define FROM_DEV x.dir = KW_DMA_DEV_TO_MEM, x.src = KW_DT_DMADEV0_REG_BASE
    CHECK(kw_dma_start(DMA, MEM_CHAN, NULL) == KW_EINVAL);
    CHECK(REFUSED(KW_EINVAL, x.len = 0u));
    CHECK(REFUSED(KW_EINVAL, x.len = 6u));
    CHECK(REFUSED(KW_EINVAL, x.src = 0xFFFFFFE0u));
    (void)kw_dma_stop(DMA, MEM_CHAN, NULL);
    CHECK(REFUSED(KW_EINVAL, x.dst = 0xFFFFFFE0u));
    (void)kw_dma_stop(DMA, MEM_CHAN, NULL);
    CHECK(REFUSED(KW_EINVAL, x.src += 1u, x.width = 2u) && REFUSED(KW_EINVAL, x.dst += 1u, x.width = 2u));
    CHECK(REFUSED(KW_EINVAL, x.src += 2u) && REFUSED(KW_EINVAL, x.dst += 2u));
    for (v = 0u; v < 256u; v++)
        if (v != 1u && v != 2u && v != 4u && v != 8u)
            CHECK(REFUSED(KW_EINVAL, x.width = (uint8_t)v));
    CHECK(REFUSED(KW_EINVAL, x.width = 3u, x.len = 63u));
    CHECK(REFUSED(KW_EINVAL, x.dir = 3u) && REFUSED(KW_EINVAL, x.dir = 255u));
    for (v = 2u; v < 256u; v++)
        if (kw_dma_burst(DMA, 4u, v) != v)
            CHECK(REFUSED(KW_EINVAL, FROM_DEV, x.burst = (uint8_t)v));
    CHECK(REFUSED(KW_EINVAL, x.dir = KW_DMA_MEM_TO_DEV, x.dst = KW_DT_DMADEV0_REG_BASE, x.burst = 3u));
    CHECK(REFUSED(KW_ENOTSUP, x.flags = 0x80u) && REFUSED(KW_ENOTSUP, x.flags = KW_DMA_F_DEV_FC));
#if !KW_CFG_DMA_CYCLIC
    CHECK(REFUSED(KW_ENOTSUP, x.flags = KW_DMA_F_CYCLIC));
#endif
    CHECK(dma_bench_accesses() == 0u && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK && cb.calls == 0u);
    unmap_both(&b);
    finish();
}

/* ---- C5, C6, C7: transfers that a peripheral paces ------------------------------------------------------
 * C5, C6, C7. 주변 장치 요청에 맞춰 진행하는 전송 */
#define PIECES 300u
static void test_receive(void)
{
    uint32_t width, k, burst, fed, piece, more, done_units;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(DEV_CHAN, dma_bench_caps.dev_req);
    for (width = 1u; width <= 4u; width *= 2u)
        for (k = 0u; k < 2u; k++) {
            burst = k == 0u ? 1u : kw_dma_burst(DMA, width, 4u);
            cb_clear();
            b = map_both(PIECES * width);
            CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, width, burst, 0u) == KW_OK);
            /* another FIFO than launch() makes, and data that come in pieces of 1 to 16 units
             * launch()가 만드는 것과 다른 FIFO를 쓰고 데이터를 1~16단위씩 나눠 받는다. */
            dmadev_shape(&dma_bench_dev, width, 16u, burst);
            for (fed = 0u, piece = 1u, more = 1u; fed < PIECES && more != 0u; piece = piece % 16u + 1u) {
                more = dmadev_feed(&dma_bench_dev, src + fed * width, piece < PIECES - fed ? piece : PIECES - fed);
                fed += more;                        /* 0: the FIFO is full, the controller takes nothing
                                                     * 0이면 FIFO가 가득 차 컨트롤러가 아무것도 받지 않는다. */
                dma_bench_run();
                done_units = dma_bench_written() / width;
                CHECK(done_units <= fed && fed - done_units < burst + 1u && cb.calls == (done_units == PIECES));
            }
            CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == b.len);
            unmap_both(&b);
            CHECK(arrived(b.len, b.len + 64u));
        }
    CHECK(dmadev_count(&dma_bench_dev, DMADEV_READS) == 6u * PIECES);
    finish();
}

static void test_transmit(void)
{
    uint32_t width, k, burst, got, last, i, bad;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(DEV_CHAN, dma_bench_caps.dev_tx_req);
    for (width = 1u; width <= 4u; width *= 2u)
        for (k = 0u; k < 3u; k++) {
            burst = k == 0u ? 1u : kw_dma_burst(DMA, width, 4u);
            cb_clear();
            b = map_both(PIECES * width);
            unmap_both(&b);                         /* dst is free: the peripheral empties into it
                                                     * dst가 비어 있어 주변 장치가 데이터를 그곳에 비운다. */
            b.len = PIECES * width;
            CHECK(kw_dma_map(src, KW_DMA_SIZE(b.len), KW_DMA_TO_DEVICE, &b.src) == KW_OK);
            CHECK(launch(DEV_CHAN, KW_DMA_MEM_TO_DEV, &b, width, burst, k == 2u ? KW_DMA_F_SRC_FIXED : 0u) == KW_OK);
            for (got = 0u, last = 1u; got < PIECES && last != 0u; got += last) {
                dma_bench_run();
                last = dmadev_drain(&dma_bench_dev, dst + got * width, 37u);
            }
            CHECK(got == PIECES && cb.calls == 1u && cb.status == KW_OK);
            kw_dma_unmap(src, KW_DMA_SIZE(b.len), KW_DMA_TO_DEVICE, b.src);
            for (i = 0u, bad = 0u; i < b.len; i++)
                bad += dst[i] != src[k == 2u ? i % width : i];
            CHECK(bad == 0u);
        }
    CHECK(dmadev_count(&dma_bench_dev, DMADEV_WRITES) == 9u * PIECES);
    finish();
}

static void test_tail(void)
{
    uint32_t burst, left = 0u;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(DEV_CHAN, dma_bench_caps.dev_req);
    burst = kw_dma_burst(DMA, 4u, 4u);
    b = map_both(4u * 101u);
    CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, burst, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK);
    unmap_both(&b);
    CHECK(arrived(b.len, b.len + 64u));

    /* a peripheral without the request for one unit: the tail stays where it is
     * 한 단위 요청이 없는 주변 장치에서는 나머지가 그대로 남는다. */
    b = map_both(4u * 101u);
    dmadev_singles(&dma_bench_dev, 0);
    cb_clear();
    CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, burst, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == (burst == 1u) && kw_dma_stop(DMA, DEV_CHAN, &left) == KW_OK && left == 4u * (101u % burst));
    unmap_both(&b);
    CHECK(arrived(b.len - left, b.len + 64u));
    finish();
}

/* ---- C8: a stop at any place ----------------------------------------------------------------------------
 * C8. 임의의 위치에서 정지 */
static void test_stop(void)
{
    static const uint32_t at[] = { 0u, 1u, 7u, 32u, 63u };
    const uint32_t len = 64u * 4u;
    uint32_t dir, i, twice, left, now, moved, taken, chan, burst, t;
    struct suite_bus b;

    for (dir = KW_DMA_MEM_TO_MEM; dir <= KW_DMA_DEV_TO_MEM; dir++) {
        fresh(0u, 0u);
        chan = dir == KW_DMA_MEM_TO_MEM ? MEM_CHAN : DEV_CHAN;
        claim(chan, dir == KW_DMA_MEM_TO_MEM ? 0u : req_of(dir));
        burst = kw_dma_burst(DMA, 4u, 4u);
        for (i = 0; i < sizeof at / sizeof at[0]; i++) {
            b = map_both(len);
            for (twice = 0; twice < 2u; twice++) {      /* the controller still has the addresses of the first time
                                                         * 컨트롤러에 첫 전송의 주소가 아직 남아 있다. */
                dma_bench_step(0u);
                taken = dmadev_count(&dma_bench_dev, DMADEV_READS);
                CHECK(launch(chan, dir, &b, 4u, burst, 0u) == KW_OK);
                dma_bench_step(at[i]);
                now = left = 0x5A5Au;
                CHECK(kw_dma_status(DMA, chan, &now) == KW_DMA_BUSY);
                CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left <= len && now >= left);
                moved = dma_bench_written();
                CHECK(residue_ok(dir, len, left, moved));
                CHECK(at[i] != 0u || (left == len && now == len && moved == 0u));
                if (dir == KW_DMA_DEV_TO_MEM) {
                    taken = dmadev_count(&dma_bench_dev, DMADEV_READS) - taken;
                    CHECK(taken >= moved / 4u && taken - moved / 4u <= dma_bench_caps.lost_on_stop);
                }
                CHECK(kw_dma_status(DMA, chan, &now) == KW_OK && now == 0u);
                dma_bench_run();
                for (t = 0; t < 1000u; t++)
                    kw_sim_time_advance(1u);
                CHECK(cb.calls == 0u && dma_bench_written() == moved);
            }
            unmap_both(&b);
            CHECK(dir == KW_DMA_MEM_TO_DEV || arrived(moved, len + 64u));
            works(chan, dir);
        }
        finish();
    }
}

/* ---- C9: the end of the transfer comes at every register access of the start and of the stop ---------------
 * C9. 시작과 정지 중 레지스터에 접근하는 각 시점에 전송을 끝낸다. */
static uint32_t fired;
static void finish_now(void *arg)
{
    (void)arg;
    fired++;
    dma_bench_run();
}

static void positions(uint32_t dir, int held)
{
    const uint32_t len = 16u * 4u, chan = dir == KW_DMA_MEM_TO_MEM ? MEM_CHAN : DEV_CHAN;
    uint32_t n, left, calls, by_stop = 0u, by_call = 0u, moved;
    struct suite_bus b;
    int r;

    fresh(0u, 0u);
    claim(chan, dir == KW_DMA_MEM_TO_MEM ? 0u : req_of(dir));
    for (n = 1u, fired = 1u; fired != 0u; n++) {
        cb_clear();
        b = map_both(len);
        dma_bench_step(0u);
        dma_bench_hold(held);
        fired = 0u;
        kw_sim_at_access(n, finish_now, NULL);
        CHECK(launch(chan, dir, &b, 4u, 1u, 0u) == KW_OK);
        left = 0x5A5Au;
        r = kw_dma_stop(DMA, chan, &left);
        calls = cb.calls;
        moved = dma_bench_written();
        CHECK(r == KW_OK && calls <= 1u && residue_ok(dir, len, left, moved) && (calls == 0u || (left == 0u && cb.status == KW_OK)));
        by_call += calls;
        by_stop += calls == 0u && left == 0u;
        CHECK(dma_bench_line() == 0);               /* the stop has cleared every cause of the channel
                                                     * 정지하면서 채널의 모든 인터럽트 원인을 지웠다. */
        CHECK(kw_dma_status(DMA, chan, NULL) == KW_OK);
        kw_sim_at_access(1u, NULL, NULL);
        dma_bench_hold(0);
        dma_bench_run();
        kw_sim_time_advance(100u);
        CHECK(cb.calls == calls && dma_bench_written() == moved);
        unmap_both(&b);
        CHECK(arrived(moved, len + 64u));
    }
    CHECK(n > 4u && (held ? by_stop != 0u && by_call == 0u : by_call != 0u));      /* the way out that this run is for
         * 이번 실행이 확인하려는 종료 경로 */
    works(chan, dir);
    finish();
}

/* The same for kw_dma_wait() whose time is up: what has ended before the stop inside it is complete.
 * kw_dma_wait() 시간이 다 됐을 때도 같다. 내부에서 정지하기 전에 이미 끝났으면 완료로 처리한다. */
static void wait_positions(void)
{
    const uint32_t len = 16u * 4u;
    uint32_t n, complete = 0u, moved;
    struct suite_bus b;
    int r;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    dma_bench_hold(1);
    for (n = 1u, fired = 1u; fired != 0u; n++) {
        b = map_both(len);
        dma_bench_step(0u);
        CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
        fired = 0u;
        kw_sim_at_access(n, finish_now, NULL);
        r = kw_dma_wait(DMA, MEM_CHAN, 0u);
        moved = dma_bench_written();
        CHECK(r == (moved == len ? KW_OK : KW_ETIMEOUT) && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
        complete += moved == len;
        kw_sim_at_access(1u, NULL, NULL);
        unmap_both(&b);
        CHECK(arrived(moved, len + 64u));
    }
    CHECK(complete != 0u);
    finish();
}

static void test_positions(void)
{
    wait_positions();
    positions(KW_DMA_MEM_TO_MEM, 0);
    positions(KW_DMA_MEM_TO_MEM, 1);
    positions(KW_DMA_DEV_TO_MEM, 0);
    positions(KW_DMA_DEV_TO_MEM, 1);
}

/* ---- C10: bus errors --------------------------------------------------------------------------------------
 * C10. 버스 오류 */
static void test_bus_error(void)
{
    const uint32_t len = 64u;
    uint32_t side, unit, held, left;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    for (side = 0u; side < 2u; side++)
        for (unit = 0u; unit < 16u; unit += 5u)
            for (held = 0u; held < 2u; held++) {
                b = map_both(len);
                cb_clear();
                dma_bench_fail((side == 0u ? b.src : b.dst) + 4u * unit, 4u);
                dma_bench_hold((int)held);
                CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
                dma_bench_run();
                if (!held) {
                    CHECK(cb.calls == 1u && cb.in_handler == 1u && cb.status == KW_EIO);
                    left = 1u;
                    CHECK(kw_dma_status(DMA, MEM_CHAN, &left) == KW_EIO && left == 0u);
                }
                left = 0x5A5Au;
                CHECK(kw_dma_stop(DMA, MEM_CHAN, &left) == KW_EIO && left == 0x5A5Au);
                CHECK(cb.calls == 1u - held && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_EIO);
                dma_bench_hold(0);
                kw_sim_time_advance(100u);
                CHECK(cb.calls == 1u - held);
                dma_bench_fail(0u, 0u);
                unmap_both(&b);
                works(MEM_CHAN, KW_DMA_MEM_TO_MEM);
                CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
            }
    /* a channel whose last transfer has failed is given back like any other
     * 직전 전송이 실패한 채널도 다른 채널과 똑같이 반납한다. */
    b = map_both(len);
    dma_bench_fail(b.src, 4u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    unmap_both(&b);
    CHECK(cb.status == KW_EIO && kw_dma_release(DMA, MEM_CHAN) == KW_OK && DMA->state->refs == 0u);
    claim(MEM_CHAN, 0u);                                    /* and the next owner does not see that failure
                                                             * 다음 소유자에게 이전 실패가 보이지 않는다. */
    CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK && kw_dma_stop(DMA, MEM_CHAN, NULL) == KW_OK);
    finish();
}

/* ---- C11: polling ------------------------------------------------------------------------------------------
 * C11. 폴링 */
static void test_polling(void)
{
    struct suite_bus b;
    uint64_t t0;
    uint32_t dt;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    claim(DEV_CHAN, dma_bench_caps.dev_req);
    dma_bench_hold(1);
    b = map_both(256u);
    CHECK(kw_dma_poll(DMA) == 0);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK && kw_dma_wait(DMA, MEM_CHAN, 10000u) == KW_OK);
    CHECK(cb.calls == 1u && cb.in_handler == 0u && dma_bench_written() == 256u);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));
    /* an error
     * 오류 */
    b = map_both(256u);
    dma_bench_fail(b.dst + 128u, 4u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK && kw_dma_wait(DMA, MEM_CHAN, 10000u) == KW_EIO);
    dma_bench_fail(0u, 0u);
    unmap_both(&b);
    /* it had ended when the time was up already
     * 시간이 다 됐을 때는 이미 끝났다. */
    b = map_both(256u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(kw_dma_wait(DMA, MEM_CHAN, 0u) == KW_OK);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));
    /* a peripheral that never asks
     * 요청을 한 번도 올리지 않는 주변 장치 */
    b = map_both(64u);
    cb_clear();
    CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dmadev_requests(&dma_bench_dev, 0, 0);
    t0 = kw_sim_time_us();
    CHECK(kw_dma_wait(DMA, DEV_CHAN, 700u) == KW_ETIMEOUT);
    dt = (uint32_t)(kw_sim_time_us() - t0);
    CHECK(dt >= 700u && dt <= 700u + KW_CFG_DMA_TIMEOUT_US && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_OK);
    dmadev_requests(&dma_bench_dev, 1, 0);
    dma_bench_run();
    CHECK(cb.calls == 0u && dma_bench_written() == 0u);     /* the hardware is off, too / 하드웨어도 꺼졌다. */
    unmap_both(&b);
    CHECK(kw_dma_release(DMA, MEM_CHAN) == KW_OK && kw_dma_wait(DMA, MEM_CHAN, 5u) == KW_EINVAL);
    unclaim(MEM_CHAN);
    dma_bench_hold(0);
    finish();
}

/* ---- C12: a register interface that breaks at any access of the probe, the start and the stop ------------------
 * C12. probe와 시작, 정지의 어느 접근에서든 레지스터 인터페이스가 고장 나는 경우 */
static int answer_ok(int r)
{
    return r == KW_OK || r == KW_ENODEV || r == KW_EIO || r == KW_EBUSY || r == KW_ETIMEOUT || r == KW_EINVAL;
}

/* One life of the controller with the fault. complete: the transfer has ended when the stop comes. Returns its accesses.
 * 장애가 있는 컨트롤러의 수명 주기 한 번. complete이면 정지를 호출할 때 전송이 끝난 상태다. 접근 횟수를 반환한다. */
static uint32_t faulty_life(enum dma_bench_fault what, uint32_t n, int complete)
{
    const uint32_t limit = KW_CFG_DMA_TIMEOUT_US + dma_bench_caps.extra_us;
    uint32_t total, left;
    struct suite_bus b;
    uint64_t t0;
    int r, s;

    dmatest_claims = 0u;
    cb_clear();
    dma_bench_fault(what, n);
    dma_bench_reset(0u);
    kw_stub_reset();
    kw_stub_start();
    if (!kw_dev_is_ready(DMA)) {
        CHECK(kw_sim_dma_live() == 0u && kw_dma_request(DMA, MEM_CHAN, 0u, done, &cb) == KW_ENODEV && DMA->state->refs == 0u);
        CHECK(answer_ok(kw_dev_error(DMA)));
        total = dma_bench_accesses();
    } else if ((r = kw_dma_request(DMA, MEM_CHAN, 0u, done, &cb)) != KW_OK) {
        CHECK(r == KW_EINVAL && what != DMA_FAULT_NONE);    /* the probe saw a controller without this channel
                                                             * probe가 확인한 컨트롤러에는 이 채널이 없었다. */
        total = dma_bench_accesses();
    } else {
        b = map_both(64u * 4u);
        dma_bench_step(0u);
        dma_bench_hold(1);                                  /* the time of the call alone, without a handler behind it
                                                             * 뒤따르는 핸들러를 뺀 호출 자체의 시간 */
        t0 = kw_sim_time_us();
        r = launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u);
        CHECK(answer_ok(r) && kw_sim_time_us() - t0 <= limit);
        if (complete)
            dma_bench_run();
        else
            dma_bench_step(8u);
        if (complete)
            dma_bench_hold(0);                              /* the handler meets the fault / 핸들러가 장애를 만난다. */
        s = KW_OK;
        if (r == KW_OK) {
            dma_bench_hold(1);
            t0 = kw_sim_time_us();
            s = kw_dma_stop(DMA, MEM_CHAN, &left);
            CHECK(answer_ok(s) && kw_sim_time_us() - t0 <= limit);
        }
        total = dma_bench_accesses();
        dma_bench_hold(0);
        kw_sim_time_advance(10u);
        CHECK(kw_irq_spurious <= KW_DT_NUM_IRQS && strstr(kw_sim_last_violation(), "storm") == NULL);
        dma_bench_fault(DMA_FAULT_NONE, 0u);                /* it works again: a stop that was not confirmed can be now
                                                             * 다시 동작하므로 이전에 확인하지 못한 정지를 이제는 확인할 수
                                                             * 있다. */
        if (s == KW_ETIMEOUT) {
            CHECK(kw_sim_dma_live() >= own_maps + 2u);
            s = kw_dma_stop(DMA, MEM_CHAN, &left);
            CHECK(s == KW_OK || s == KW_EIO);
        }
        CHECK(cb.calls <= 1u);
        unmap_both(&b);
        dma_bench_run();
        CHECK(kw_dma_release(DMA, MEM_CHAN) == KW_OK);
    }
    dma_bench_run();
    CHECK(dma_bench_refused() == 0u);                       /* no access outside a live mapping, ever
                                                             * 유효한 매핑 밖에는 한 번도 접근하지 않는다. */
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    return total;
}

static void test_faults(void)
{
    static const enum dma_bench_fault what[] = { DMA_FAULT_ZEROS, DMA_FAULT_ONES, DMA_FAULT_DEAF };
    uint32_t i, n, total, dead = 0u, alive = 0u;
    int complete;

    fresh(0u, 0u);
    for (complete = 0; complete < 2; complete++) {
        total = faulty_life(DMA_FAULT_NONE, 0u, complete);
        CHECK(total > 4u && kw_sim_violations == 0u);
        for (i = 0; i < sizeof what / sizeof what[0]; i++)
            for (n = 1u; n <= total; n++) {
                kw_irq_spurious = 0u;
                (void)faulty_life(what[i], n, complete);
                if (kw_dev_is_ready(DMA))
                    alive++;
                else
                    dead++;
            }
    }
    CHECK(alive != 0u && dead != 0u);
}

/* ---- C13: suspend and resume --------------------------------------------------------------------------------
 * C13. 절전 진입과 복귀 */
static void test_suspend(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    b = map_both(256u);
    dma_bench_step(0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(DMA) && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_DMA_BUSY);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK);            /* the refusal did not disturb it / 거부해도 영향이 없었다. */
    CHECK(kw_pm_suspend() == KW_OK && kw_dev_state(DMA) == KW_DEV_SUSPENDED);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_ENODEV);
    CHECK(kw_dma_poll(DMA) == 0 && kw_dma_stop(DMA, MEM_CHAN, NULL) == KW_OK && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
    CHECK(kw_dma_request(DMA, DEV_CHAN, 0u, done, &cb) == KW_ENODEV);
    CHECK(DMA->drv->isr(DMA) == 0);                         /* a poll that has seen it ready just before
                                                             * 직전에 준비 상태를 확인한 폴링 */
    CHECK(dma_bench_accesses() == 0u);                      /* its clock may be off / 클록이 꺼져 있을 수 있다. */
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(DMA));
    unmap_both(&b);
    works(MEM_CHAN, KW_DMA_MEM_TO_MEM);                     /* the channel is still this consumer's
                                                             * 이 사용자가 여전히 채널을 소유한다. */
    finish();
}

/* A failed resume leaves the clock off. Unbind still has to release permanent mappings.
 * 복귀 실패 뒤에는 클록이 꺼진 채 남는다. 그래도 연결을 해제할 때 영구 매핑을 풀어야 한다. */
void test_failed_resume_remove(void)
{
    fresh(0u, 0u);
    CHECK(kw_pm_suspend() == KW_OK);
    dma_bench_fault(DMA_FAULT_ZEROS, 1u);
    CHECK(kw_pm_resume() != 0 && kw_dev_state(DMA) == KW_DEV_FAILED);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    finish();
    CHECK(dma_bench_accesses() == 0u);
}

/* ---- C22: the interrupt of a completion that a stop or a poll has consumed ----------------------------------------
 * C22. 정지나 폴링이 이미 처리한 완료 인터럽트 */
/* The interrupt controller has latched it, and the handler comes when there is nothing left to do.
 * 인터럽트 컨트롤러가 이미 래치했으므로 할 일이 없어진 뒤에 핸들러가 실행된다. */
static void latched(void)
{
    uint32_t line;

    for (line = 0u; line < KW_DT_NUM_IRQS && kw_irq_devs[line] != DMA; line++) { }
    kw_irq_dispatch(line);
}

static void test_latched(void)
{
    uint32_t i, left;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    b = map_both(64u);
    for (i = 0u; i < 300u; i++) {                           /* the driver core masks a line after 100 runs for nothing
                                                             * 할 일 없이 100번 실행되면 드라이버 코어가 선을 마스킹한다. */
        dma_bench_hold(1);
        cb_clear();
        CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
        dma_bench_run();
        if (i % 2u == 0u)
            CHECK(kw_dma_stop(DMA, MEM_CHAN, &left) == KW_OK && left == 0u && cb.calls == 0u);
        else
            CHECK(kw_dma_poll(DMA) == 1 && cb.calls == 1u);
        CHECK(kw_dma_poll(DMA) == 0);                       /* says what it has done itself / 자신이 직접 처리한 일만 보고한다. */
        latched();
        dma_bench_hold(0);
    }
    CHECK(kw_irq_spurious == 0u);
    unmap_both(&b);
    works(MEM_CHAN, KW_DMA_MEM_TO_MEM);
    for (i = 0u; i < 100u; i++)                             /* a line that fires for nothing is masked as ever
                                                             * 불필요하게 인터럽트가 발생하는 선은 이전처럼 마스킹한다. */
        latched();
    CHECK(kw_irq_spurious == 1u);
    dma_bench_hold(0);
    kw_irq_spurious = 0u;
    finish();
}

/* ---- C14: rings -----------------------------------------------------------------------------------------------
 * C14. 링 */
#if KW_CFG_DMA_CYCLIC
#define RING 64u
static void ring_feed(uint32_t units)
{
    static const uint8_t data[4] = { 1, 2, 3, 4 };

    while (units != 0u) {
        if (dmadev_feed(&dma_bench_dev, data, 1u) != 0u) {
            units--;
            continue;
        }
        dma_bench_run();
        if (dmadev_feed(&dma_bench_dev, data, 1u) == 0u)
            break;                                          /* the controller takes nothing: the checks behind this fail
                                                             * 컨트롤러가 아무것도 받지 않아 뒤의 검사가 실패한다. */
        units--;
    }
    dma_bench_run();
}

static void test_ring(void)
{
    uint32_t left = 0u;
    struct suite_bus b;

    fresh(0u, 0u);
    if (dma_bench_caps.ring_units != 0u && dma_bench_caps.ring_units < RING) {
        finish();
        return;
    }
    claim(DEV_CHAN, dma_bench_caps.dev_req);
    b = map_both(RING * 4u);
    CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    dmadev_shape(&dma_bench_dev, 4u, 16u, 1u);              /* without what launch() has put in
                                                             * launch()가 넣은 것은 제외한다. */
    ring_feed(200u);
    CHECK(cb.calls == 3u && cb.in_handler == 3u && cb.status == KW_OK && dma_bench_written() == 800u);
    CHECK(kw_dma_status(DMA, DEV_CHAN, &left) == KW_DMA_BUSY && left == (3u * RING + RING - 200u) * 4u);
    if (!dma_bench_caps.ring_by_irq) {
        dma_bench_hold(1);
        ring_feed(5u * RING);
        CHECK(cb.calls == 3u);
        dma_bench_hold(0);
        CHECK(cb.calls == 4u && kw_dma_status(DMA, DEV_CHAN, &left) == KW_DMA_BUSY && left == (3u * RING + RING - 200u) * 4u);
    }
    cb_clear();
    left = 0u;
    CHECK(kw_dma_stop(DMA, DEV_CHAN, &left) == KW_OK && left == (3u * RING + RING - 200u) * 4u);
    dmadev_shape(&dma_bench_dev, 4u, 16u, 1u);
    (void)dmadev_feed(&dma_bench_dev, src, 16u);
    dma_bench_run();
    kw_sim_time_advance(1000u);
    CHECK(cb.calls == 0u && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_OK);
    unmap_both(&b);
    works(DEV_CHAN, KW_DMA_DEV_TO_MEM);
    /* an error ends a ring
     * 오류가 나면 링이 끝난다. */
    b = map_both(RING * 4u);
    dma_bench_fail(b.dst + 4u * 9u, 4u);
    CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_EIO && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EIO);
    unmap_both(&b);
    finish();
}
#else
static void test_ring(void) { }
#endif

/* ---- C15: hardware that does not stop ----------------------------------------------------------------------------
 * C15. 멈추지 않는 하드웨어 */
/* A receive that waits for data, on hardware that confirms no stop.
 * 어떤 정지도 확인해 주지 않는 하드웨어에서 데이터를 기다리는 수신 */
static struct suite_bus hang(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(DEV_CHAN, dma_bench_caps.dev_req);
    b = map_both(64u);
    CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dmadev_requests(&dma_bench_dev, 0, 0);
    dma_bench_stuck(1);
    return b;
}

static void test_stuck(void)
{
    uint32_t left = 0x5A5Au;
    struct suite_bus b = hang();
    uint64_t t0 = kw_sim_time_us();

    CHECK(kw_dma_stop(DMA, DEV_CHAN, &left) == KW_ETIMEOUT && left == 0x5A5Au);
    CHECK(kw_sim_time_us() - t0 <= KW_CFG_DMA_TIMEOUT_US + dma_bench_caps.extra_us);
    CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_DMA_BUSY && kw_dma_request(DMA, DEV_CHAN, 0u, done, &cb) == KW_EBUSY);
#if KW_CFG_MODULES
    /* the unload of a module sees it, too, and has to come again: the channel stays this owner's
     * 모듈을 내리는 쪽에서도 이 상태가 보여 다시 시도해야 한다. 채널은 이 소유자에게 계속 속한다. */
    CHECK(kw_dma_purge((uintptr_t)&cb, (uintptr_t)&cb + sizeof cb) == 1u);
    CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_DMA_BUSY && DMA->state->refs == 1u);
#endif
    dma_bench_stuck(0);
    CHECK(kw_dma_stop(DMA, DEV_CHAN, &left) == KW_OK && left == 64u && cb.calls == 0u);
    unmap_both(&b);
    works(DEV_CHAN, KW_DMA_DEV_TO_MEM);
    finish();
}

/* A channel that is released while it does not stop belongs to nobody, and its old owner never hears of it again. The next
 * request takes it over as soon as the hardware has stopped.
 * 멈추지 않는 채널을 반납하면 소유자가 없어지며 이전 소유자는 그 뒤로 통지를 받지 않는다. 하드웨어가 멈추는 즉시 다음 요청이
 * 채널을 인계받는다. */
static uint32_t second_calls;
static void second(void *arg, int status) { second_calls += arg == &second_calls && status == KW_OK; }

static void lose(void)
{
    static const struct kw_dma_xfer x = { .src = 0x80000000u, .dst = 0x81000000u, .len = 4u, .width = 4u };
    uint32_t left = 0x5A5Au;
    uint64_t t0;

    CHECK(kw_dma_stop(DMA, DEV_CHAN, &left) == KW_ETIMEOUT && kw_dma_release(DMA, DEV_CHAN) == KW_ETIMEOUT);
    unclaim(DEV_CHAN);
    CHECK(kw_dma_stop(DMA, DEV_CHAN, &left) == KW_EINVAL && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL);
    CHECK(kw_dma_start(DMA, DEV_CHAN, &x) == KW_EINVAL && kw_dma_release(DMA, DEV_CHAN) == KW_EINVAL && left == 0x5A5Au);
    CHECK(DMA->state->refs == 1u && DMA->drv->suspend(DMA) == KW_EBUSY && kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(DMA));
    t0 = kw_sim_time_us();
    CHECK(kw_dma_request(DMA, DEV_CHAN, 0u, second, &second_calls) == KW_EBUSY && DMA->state->refs == 1u);
    CHECK(kw_sim_time_us() - t0 <= KW_CFG_DMA_TIMEOUT_US + dma_bench_caps.extra_us);
}

static void test_lost(void)
{
    const uint32_t len = 128u;
    uint32_t data;
    struct suite_bus b, c;

    for (data = 0u; data < 2u; data++) {
        b = hang();
        lose();
        if (data != 0u) {                       /* the peripheral asks again, against the rule: whatever the channel makes of it
                                                 * 주변 장치가 규칙을 어기고 다시 요청한다. 채널이 어떻게 처리해도 된다. */
            dmadev_requests(&dma_bench_dev, 1, 0);
            dma_bench_run();
        }
        dma_bench_stuck(0);
        dma_bench_run();
        (void)kw_dma_poll(DMA);
        dmadev_requests(&dma_bench_dev, 0, 0);
        CHECK(cb.calls == 0u && DMA->state->refs == 1u);
        second_calls = 0u;
        CHECK(kw_dma_request(DMA, DEV_CHAN, dma_bench_caps.dev_req, second, &second_calls) == KW_OK && DMA->state->refs == 1u);
        CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_OK);     /* and the new owner sees nothing of the last transfer
                                                                 * 새 소유자는 이전 전송의 영향을 받지 않는다. */
        unmap_both(&b);
        c = map_both(len);
        CHECK(launch(DEV_CHAN, KW_DMA_DEV_TO_MEM, &c, 4u, 1u, 0u) == KW_OK);
        dma_bench_run();
        unmap_both(&c);
        CHECK(arrived(len, len + 64u) && second_calls == 1u && cb.calls == 0u);
        CHECK(kw_dma_release(DMA, DEV_CHAN) == KW_OK && DMA->state->refs == 0u);
        finish();
    }
#if KW_CFG_MODULES
    /* the unload of the module that was its owner: the channel counts as long as the hardware has not stopped
     * 이전 소유자였던 모듈을 내린다. 하드웨어가 멈출 때까지 이 채널도 센다. */
    b = hang();
    lose();
    CHECK(kw_dma_purge((uintptr_t)&cb, (uintptr_t)&cb + sizeof cb) == 1u && DMA->state->refs == 1u);
    CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL && kw_dma_request(DMA, DEV_CHAN, 0u, NULL, NULL) == KW_EBUSY);
    dma_bench_stuck(0);
    CHECK(kw_dma_purge((uintptr_t)&cb, (uintptr_t)&cb + sizeof cb) == 1u && DMA->state->refs == 0u);
    CHECK(kw_dma_purge((uintptr_t)&cb, (uintptr_t)&cb + sizeof cb) == 0u && cb.calls == 0u);
    unmap_both(&b);
    finish();
#endif
}

/* ---- C16, C17: another IP at the address; a derived chip with fewer channels ------------------------------------------
 * C16, C17. 같은 주소에 있는 다른 IP와 채널 수가 적은 파생 칩 */
static void test_absent(void)
{
    static const enum dma_bench_fault what[] = { DMA_FAULT_ZEROS, DMA_FAULT_ONES, DMA_FAULT_OTHER };
    uint32_t i;

    for (i = 0; i < sizeof what / sizeof what[0]; i++) {
        dmatest_claims = DMATEST_DEV;
        dma_bench_fault(what[i], 1u);
        dma_bench_reset(0u);
        kw_stub_reset();
        kw_stub_start();
        CHECK(kw_dev_state(DMA) == KW_DEV_FAILED && kw_dev_error(DMA) == KW_ENODEV && dma_bench_writes() == 0u);
        CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, done, &cb) == KW_ENODEV && kw_dma_burst(DMA, 4u, 16u) == 1u);
        CHECK(kw_dev_state(&kw_dev_dmatest0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dmatest0) == KW_ENODEV);
        CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    }
    dma_bench_fault(DMA_FAULT_NONE, 0u);
}

static void test_fewer_channels(void)
{
    uint32_t chan;

    fresh(1u, 0u);
    if (dma_bench_caps.nchan <= MEM_CHAN) {
        CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, done, &cb) == KW_EINVAL && DMA->state->refs == 0u);
        for (chan = 0u; chan < dma_bench_caps.nchan; chan++) {
            claim(chan, dma_bench_caps.dev_req);
            works(chan, KW_DMA_MEM_TO_MEM);
        }
        works(DEV_CHAN, KW_DMA_DEV_TO_MEM);
        finish();
        /* the consumer that names the missing channel fails, and leaves nothing claimed
         * 없는 채널을 지정한 사용자는 실패하며 확보한 채널을 남기지 않는다. */
        fresh(1u, DMATEST_DEV | DMATEST_MEM);
        CHECK(kw_dev_state(&kw_dev_dmatest0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dmatest0) == KW_EINVAL);
        CHECK(DMA->state->refs == 0u && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL);
    }
    finish();
}

/* ---- C18, C19: the consumer as dma.h describes it ----------------------------------------------------------------------
 * C18, C19. dma.h에서 설명한 사용자 */
static struct dmatest_data *consumer(void) { return kw_dev_dmatest0.data; }

/* A world with the consumer, and `units` units waiting for it.
 * 사용자와 이를 기다리는 `units`개 단위가 있는 환경 */
static void consumer_world(uint32_t variant, uint32_t units)
{
    uint32_t i;

    fresh(variant, DMATEST_DEV);
    CHECK(kw_dev_is_ready(&kw_dev_dmatest0));
    dmadev_shape(&dma_bench_dev, 4u, DMADEV_DEPTH_MAX, dma_bench_dev.threshold);  /* as the driver set it
         * 드라이버가 설정한 대로 */
    for (i = 0; i < 1024u; i++)
        src[i] = (uint8_t)(i * 11u + (i >> 8) + 3u);
    memset(dst, EMPTY, 1024u);
    CHECK(dmadev_feed(&dma_bench_dev, src, units) == units);
}

static uint32_t fail_unit;
static void fail_there(void *arg)           /* at the first register access of the start: the buffer is mapped
                                             * 시작 과정에서 첫 레지스터에 접근할 때 버퍼가 매핑돼 있다. */
{
    (void)arg;
    dma_bench_fail(consumer()->bus + 4u * fail_unit, 4u);
}

static void consumer_error(uint32_t unit, int hold, int blind)
{
    uint32_t left = 0u;

    consumer_world(0u, 64u);
    fail_unit = unit;
    dma_bench_hold(hold);
    dmatest_blind = blind;
    kw_sim_at_access(1u, fail_there, NULL);
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_EIO && left == 256u);
    CHECK(consumer()->callbacks == !blind && kw_sim_dma_live() == own_maps);
    /* the next operation starts from nothing
     * 다음 동작은 빈 상태에서 시작한다. */
    dma_bench_fail(0u, 0u);
    dma_bench_hold(0);
    dmatest_blind = 0;
    dmadev_shape(&dma_bench_dev, 4u, DMADEV_DEPTH_MAX, dma_bench_dev.threshold);  /* as the driver set it
         * 드라이버가 설정한 대로 */
    CHECK(dmadev_feed(&dma_bench_dev, src, 64u) == 64u);
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_OK && left == 0u && arrived(256u, 320u));
    finish();
}

static void device_error(void *arg) { (void)arg; dmadev_error(&dma_bench_dev); }

static void test_consumer(void)
{
    uint32_t left = 1u, whole;

    consumer_world(0u, 64u);
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_OK && left == 0u);
    CHECK(consumer()->callbacks == 1u && arrived(256u, 320u) && kw_sim_dma_live() == own_maps);
    finish();
    consumer_error(63u, 0, 0);
    consumer_error(63u, 1, 0);
    consumer_error(63u, 1, 1);
    consumer_error(20u, 0, 0);

    /* the data stop halfway, in the middle of a burst: the controller waits for the units that are missing, because the
     * threshold of the peripheral is the burst
     * 데이터가 절반쯤에서 버스트 중간에 끊긴다. 주변 장치의 임계값이 버스트 크기라 컨트롤러는 모자란 단위를 기다린다. */
    consumer_world(0u, 35u);
    whole = 35u - 35u % consumer()->burst;
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_ETIMEOUT && left == 4u * (64u - whole));
    CHECK(consumer()->callbacks == 0u && arrived(4u * whole, 320u) && kw_sim_dma_live() == own_maps);
    finish();

    consumer_world(0u, 64u);                /* complete, but nobody has served the interrupt when the time is up
                                             * 완료됐지만 시간이 다 됐을 때까지 아무도 인터럽트를 처리하지 않았다. */
    dma_bench_hold(1);
    dmatest_blind = 1;
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 5000u, &left) == KW_OK && left == 0u);
    dma_bench_hold(0);
    kw_sim_time_advance(100u);
    CHECK(consumer()->callbacks == 0u && arrived(256u, 320u) && kw_sim_dma_live() == own_maps);
    finish();

    consumer_world(0u, 0u);                 /* the peripheral ends the operation / 주변 장치가 동작을 끝낸다. */
    kw_sim_at_access(1u, device_error, NULL);
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_EIO && left == 256u && consumer()->callbacks == 0u);
    CHECK(kw_sim_time_us() < 20000u);
    finish();
}

static void test_consumer_stuck(void)
{
    uint32_t left = 0u;

    consumer_world(0u, 0u);
    dma_bench_stuck(1);
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 5000u, &left) == KW_EIO && left == 256u);
    /* the buffer is the caller's again, and the channel is nobody's
     * 버퍼는 다시 호출자 소유이고 채널은 소유자가 없다. */
    CHECK(kw_sim_dma_live() == own_maps && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL && DMA->state->refs == 1u);
    CHECK(dmadev_feed(&dma_bench_dev, src, 64u) == 64u);        /* the data comes too late: nobody asks for it
                                                                 * 데이터가 너무 늦게 와 아무도 요청하지 않는다. */
    dma_bench_run();
    CHECK(dma_bench_refused() == 0u && dma_bench_written() == 0u && kw_sim_violations == 0u);
    CHECK(kw_test_read(&kw_dev_dmatest0, dst + 512, 64u, 5000u, &left) == KW_ENOTSUP && left == 256u);
    kw_dev_dmatest0.drv->remove(&kw_dev_dmatest0);
    dma_bench_stuck(0);
    dma_bench_run();
    CHECK(consumer()->callbacks == 0u);
    CHECK(kw_dma_request(DMA, DEV_CHAN, 0u, NULL, NULL) == KW_OK && kw_dma_release(DMA, DEV_CHAN) == KW_OK);
    CHECK(DMA->state->refs == 0u);
    finish();
}

/* ---- C20: the burst is what this build has ---------------------------------------------------------------------------------
 * C20. 이 빌드가 지원하는 버스트 사용 */
static void test_burst(void)
{
    uint32_t variant, width, want, b, best, bad, left;

    for (variant = 0u; variant < 2u; variant++) {
        consumer_world(variant, 64u);
        for (width = 1u, bad = 0u; width <= 8u; width *= 2u)
            for (want = 0u; want < 256u; want++) {
                for (b = 1u, best = 1u; b <= 128u && b <= want; b *= 2u)
                    if ((dma_bench_caps.bursts & b) != 0u && b * width <= dma_bench_caps.burst_bytes)
                        best = b;
                bad += kw_dma_burst(DMA, width, want) != best;
            }
        CHECK(bad == 0u);
        /* the same consumer on both builds, with the threshold that fits
         * 두 빌드에서 같은 사용자가 각각 맞는 임계값을 쓴다. */
        CHECK(consumer()->burst == kw_dma_burst(DMA, 4u, DMATEST_DEPTH / 2u));
        CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_OK && left == 0u && arrived(256u, 320u));
        finish();
    }
}

/* ---- C21: a module that goes ------------------------------------------------------------------------------------------------
 * C21. 모듈을 내릴 때 */
#if KW_CFG_MODULES
static void other_done(void *arg, int status) { (void)arg; (void)status; }

static void test_purge(void)
{
    static uint32_t module[8], other;
    const uintptr_t lo = (uintptr_t)module, hi = lo + sizeof module;
    const uint32_t third = DEV_CHAN == 0u ? 1u : 0u;
    struct suite_bus b;

    fresh(0u, 0u);
    b = map_both(256u);
    dma_bench_step(0u);
    CHECK(kw_dma_purge(lo, hi) == 0u);
    /* its argument lies in the module; at the first and at the last byte of the block
     * 인자가 모듈 안에 있다. 블록의 첫 바이트와 마지막 바이트에서 검사한다. */
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, other_done, module) == KW_OK);
    CHECK(kw_dma_request(DMA, DEV_CHAN, 0u, NULL, (char *)module + sizeof module - 1u) == KW_OK);
    if (third < dma_bench_caps.nchan && third != MEM_CHAN)
        claim(third, 0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(kw_dma_purge(hi, hi + 4u) == 0u && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_DMA_BUSY);
    CHECK(kw_dev_cb_purge(lo, hi) == 2u);                   /* what the module loader calls / 모듈 로더가 호출하는 함수 */
    CHECK(DMA->state->refs == (claimed != 0u) && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_EINVAL);
    CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL && kw_dma_purge(lo, hi) == 0u);
    unmap_both(&b);
    dma_bench_run();
    CHECK(dma_bench_written() == 0u && dma_bench_refused() == 0u);
    if (claimed != 0u)
        works(third, KW_DMA_MEM_TO_MEM);
    /* its callback lies in the module; a free slot that still names it is nobody's
     * 콜백이 모듈 안에 있다. 아직 해당 콜백을 가리켜도 빈 slot에는 소유자가 없다. */
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, other_done, &other) == KW_OK);
    CHECK(kw_dma_purge((uintptr_t)other_done, (uintptr_t)other_done + 2u) == 1u);
    CHECK(kw_dma_purge((uintptr_t)other_done, (uintptr_t)other_done + 2u) == 0u && DMA->state->refs == (claimed != 0u));
    finish();
}

#else
static void test_purge(void) { }
#endif

/* ---- a start, a stop and a release that meet each other ------------------------------------------------------------------------
 * 시작, 정지, 반납이 겹칠 때 */
static void test_release(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    b = map_both(256u);
    dma_bench_step(0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_step(3u);
    CHECK(kw_dma_release(DMA, MEM_CHAN) == KW_OK && DMA->state->refs == 0u);    /* it runs: stopped first
         * 동작 중이라 먼저 멈춘다. */
    unclaim(MEM_CHAN);
    unmap_both(&b);
    dma_bench_run();
    CHECK(cb.calls == 0u && dma_bench_refused() == 0u);
    /* the next owner sees nothing of the last one
     * 다음 소유자에게 이전 전송의 흔적이 보이지 않는다. */
    claim(MEM_CHAN, 0u);
    CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
    works(MEM_CHAN, KW_DMA_MEM_TO_MEM);
    finish();
    /* the same without a callback
     * 콜백 없이도 같은 테스트를 한다. */
    fresh(0u, 0u);
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, NULL, NULL) == KW_OK);
    b = map_both(256u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK && kw_dma_release(DMA, MEM_CHAN) == KW_OK);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));
    finish();
}

int main(void)
{
    static const struct { const char *name; void (*fn)(void); } cases[] = {
        { "claim", test_claim }, { "copy", test_copy }, { "lengths", test_lengths }, { "arguments", test_arguments },
        { "receive", test_receive }, { "transmit", test_transmit }, { "tail", test_tail }, { "stop", test_stop },
        { "positions", test_positions }, { "bus error", test_bus_error }, { "polling", test_polling },
        { "faults", test_faults }, { "suspend", test_suspend }, { "latched", test_latched }, { "ring", test_ring }, { "stuck", test_stuck },
        { "lost", test_lost },
        { "absent", test_absent }, { "fewer channels", test_fewer_channels }, { "consumer", test_consumer },
        { "consumer stuck", test_consumer_stuck }, { "burst", test_burst }, { "purge", test_purge },
        { "release", test_release }, { "extra", dma_bench_extra },
    };
    uint32_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        running = cases[i].name;
        cases[i].fn();
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
