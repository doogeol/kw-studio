/* What every DMA controller must do behind the interface of its class: the common cases, run unchanged on each of them. See
 * dma_bench.h. One host thread and virtual time: every run is the same. */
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

/* Aligned for the widest unit as well, which is more than kw_dma_map() asks for without a data cache. */
uint8_t src[SUITE_BYTES + 128u] __attribute__((aligned(32)));
uint8_t dst[SUITE_BYTES + 128u] __attribute__((aligned(32)));
struct suite_cb cb;
static uint32_t claimed;            /* channels of claim() */
static uint32_t own_maps;           /* mappings that the driver of the controller keeps while it is bound */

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

/* Of finish(): the test has given the channel back itself. */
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
 * the controller. "Nothing is left" is no estimate. */
static int residue_ok(uint32_t dir, uint32_t len, uint32_t left, uint32_t moved)
{
    uint32_t over = 4u * (dir == KW_DMA_MEM_TO_MEM ? dma_bench_caps.over_on_copy : dma_bench_caps.over_on_stop);

    return left <= len && len - left <= moved && moved <= len - left + over && (left != 0u || moved == len);
}

/* The request for a direction. */
static uint32_t req_of(uint32_t dir)
{
    return dir == KW_DMA_MEM_TO_DEV ? dma_bench_caps.dev_tx_req : dma_bench_caps.dev_req;
}

/* A whole transfer that nobody disturbs still works on the channel. */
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

/* ---- C1: channels are claimed and given back ------------------------------------------------------------ */
static void test_claim(void)
{
    static const struct kw_dma_xfer x = { .src = 0x80000000u, .dst = 0x81000000u, .len = 4u, .width = 4u };
    uint32_t left = 0x5A5Au, n, chan;

    fresh(0u, 0u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);            /* counts from here */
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

/* ---- C2, C3: copies ------------------------------------------------------------------------------------- */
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

    /* it has ended, but its handler has not run yet: the channel is still busy, also when the hardware is not */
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

    /* a source or a destination that does not advance: the first unit everywhere, the last unit in one place */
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

/* ---- C4: what a start refuses --------------------------------------------------------------------------- */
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
    CHECK(REFUSED(KW_EINVAL, x.len = 0u));
    CHECK(REFUSED(KW_EINVAL, x.len = 6u));
    CHECK(REFUSED(KW_EINVAL, x.src = 0xFFFFFFE0u));
    (void)kw_dma_stop(DMA, MEM_CHAN, NULL);
    CHECK(REFUSED(KW_EINVAL, x.dst = 0xFFFFFFE0u));
    (void)kw_dma_stop(DMA, MEM_CHAN, NULL);
    CHECK(REFUSED(KW_EINVAL, x.src += 1u, x.width = 2u) && REFUSED(KW_EINVAL, x.dst += 1u, x.width = 2u));
    CHECK(REFUSED(KW_EINVAL, x.src += 2u) && REFUSED(KW_EINVAL, x.dst += 2u));
    CHECK(REFUSED(KW_EINVAL, x.width = 0u) && REFUSED(KW_EINVAL, x.width = 3u, x.len = 63u) && REFUSED(KW_EINVAL, x.width = 16u));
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

/* ---- C5, C6, C7: transfers that a peripheral paces ------------------------------------------------------ */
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
            /* another FIFO than launch() makes, and data that come in pieces of 1 to 16 units */
            dmadev_shape(&dma_bench_dev, width, 16u, burst);
            for (fed = 0u, piece = 1u, more = 1u; fed < PIECES && more != 0u; piece = piece % 16u + 1u) {
                more = dmadev_feed(&dma_bench_dev, src + fed * width, piece < PIECES - fed ? piece : PIECES - fed);
                fed += more;                        /* 0: the FIFO is full, the controller takes nothing */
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
            unmap_both(&b);                         /* dst is free: the peripheral empties into it */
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

    /* a peripheral without the request for one unit: the tail stays where it is */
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

/* ---- C8: a stop at any place ---------------------------------------------------------------------------- */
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
            for (twice = 0; twice < 2u; twice++) {      /* the controller still has the addresses of the first time */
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

/* ---- C9: the end of the transfer comes at every register access of the start and of the stop --------------- */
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
        CHECK(dma_bench_line() == 0);               /* the stop has cleared every cause of the channel */
        CHECK(kw_dma_status(DMA, chan, NULL) == KW_OK);
        kw_sim_at_access(1u, NULL, NULL);
        dma_bench_hold(0);
        dma_bench_run();
        kw_sim_time_advance(100u);
        CHECK(cb.calls == calls && dma_bench_written() == moved);
        unmap_both(&b);
        CHECK(arrived(moved, len + 64u));
    }
    CHECK(n > 4u && (held ? by_stop != 0u && by_call == 0u : by_call != 0u));      /* the way out that this run is for */
    works(chan, dir);
    finish();
}

/* The same for kw_dma_wait() whose time is up: what has ended before the stop inside it is complete. */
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

/* ---- C10: bus errors -------------------------------------------------------------------------------------- */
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
    /* a channel whose last transfer has failed is given back like any other */
    b = map_both(len);
    dma_bench_fail(b.src, 4u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    unmap_both(&b);
    CHECK(cb.status == KW_EIO && kw_dma_release(DMA, MEM_CHAN) == KW_OK && DMA->state->refs == 0u);
    claim(MEM_CHAN, 0u);                                    /* and the next owner does not see that failure */
    CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK && kw_dma_stop(DMA, MEM_CHAN, NULL) == KW_OK);
    finish();
}

/* ---- C11: polling ------------------------------------------------------------------------------------------ */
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
    /* an error */
    b = map_both(256u);
    dma_bench_fail(b.dst + 128u, 4u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK && kw_dma_wait(DMA, MEM_CHAN, 10000u) == KW_EIO);
    dma_bench_fail(0u, 0u);
    unmap_both(&b);
    /* it had ended when the time was up already */
    b = map_both(256u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(kw_dma_wait(DMA, MEM_CHAN, 0u) == KW_OK);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));
    /* a peripheral that never asks */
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
    CHECK(cb.calls == 0u && dma_bench_written() == 0u);     /* the hardware is off, too */
    unmap_both(&b);
    CHECK(kw_dma_release(DMA, MEM_CHAN) == KW_OK && kw_dma_wait(DMA, MEM_CHAN, 5u) == KW_EINVAL);
    unclaim(MEM_CHAN);
    dma_bench_hold(0);
    finish();
}

/* ---- C12: a register interface that breaks at any access of the probe, the start and the stop ------------------ */
static int answer_ok(int r)
{
    return r == KW_OK || r == KW_ENODEV || r == KW_EIO || r == KW_EBUSY || r == KW_ETIMEOUT || r == KW_EINVAL;
}

/* One life of the controller with the fault. complete: the transfer has ended when the stop comes. Returns its accesses. */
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
        CHECK(r == KW_EINVAL && what != DMA_FAULT_NONE);    /* the probe saw a controller without this channel */
        total = dma_bench_accesses();
    } else {
        b = map_both(64u * 4u);
        dma_bench_step(0u);
        dma_bench_hold(1);                                  /* the time of the call alone, without a handler behind it */
        t0 = kw_sim_time_us();
        r = launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u);
        CHECK(answer_ok(r) && kw_sim_time_us() - t0 <= limit);
        if (complete)
            dma_bench_run();
        else
            dma_bench_step(8u);
        if (complete)
            dma_bench_hold(0);                              /* the handler meets the fault */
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
        dma_bench_fault(DMA_FAULT_NONE, 0u);                /* it works again: a stop that was not confirmed can be now */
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
    CHECK(dma_bench_refused() == 0u);                       /* no access outside a live mapping, ever */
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

/* ---- C13: suspend and resume -------------------------------------------------------------------------------- */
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
    CHECK(cb.calls == 1u && cb.status == KW_OK);            /* the refusal did not disturb it */
    CHECK(kw_pm_suspend() == KW_OK && kw_dev_state(DMA) == KW_DEV_SUSPENDED);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_ENODEV);
    CHECK(kw_dma_poll(DMA) == 0 && kw_dma_stop(DMA, MEM_CHAN, NULL) == KW_OK && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
    CHECK(kw_dma_request(DMA, DEV_CHAN, 0u, done, &cb) == KW_ENODEV);
    CHECK(DMA->drv->isr(DMA) == 0);                         /* a poll that has seen it ready just before */
    CHECK(dma_bench_accesses() == 0u);                      /* its clock may be off */
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(DMA));
    unmap_both(&b);
    works(MEM_CHAN, KW_DMA_MEM_TO_MEM);                     /* the channel is still this consumer's */
    finish();
}

/* A failed resume leaves the clock off. Unbind still has to release permanent mappings. */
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

/* ---- C22: the interrupt of a completion that a stop or a poll has consumed ---------------------------------------- */
/* The interrupt controller has latched it, and the handler comes when there is nothing left to do. */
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
    for (i = 0u; i < 300u; i++) {                           /* the driver core masks a line after 100 runs for nothing */
        dma_bench_hold(1);
        cb_clear();
        CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
        dma_bench_run();
        if (i % 2u == 0u)
            CHECK(kw_dma_stop(DMA, MEM_CHAN, &left) == KW_OK && left == 0u && cb.calls == 0u);
        else
            CHECK(kw_dma_poll(DMA) == 1 && cb.calls == 1u);
        CHECK(kw_dma_poll(DMA) == 0);                       /* says what it has done itself */
        latched();
        dma_bench_hold(0);
    }
    CHECK(kw_irq_spurious == 0u);
    unmap_both(&b);
    works(MEM_CHAN, KW_DMA_MEM_TO_MEM);
    for (i = 0u; i < 100u; i++)                             /* a line that fires for nothing is masked as ever */
        latched();
    CHECK(kw_irq_spurious == 1u);
    dma_bench_hold(0);
    kw_irq_spurious = 0u;
    finish();
}

/* ---- C14: rings ----------------------------------------------------------------------------------------------- */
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
            break;                                          /* the controller takes nothing: the checks behind this fail */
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
    dmadev_shape(&dma_bench_dev, 4u, 16u, 1u);              /* without what launch() has put in */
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
    /* an error ends a ring */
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

/* ---- C15: hardware that does not stop ---------------------------------------------------------------------------- */
/* A receive that waits for data, on hardware that confirms no stop. */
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
    /* the unload of a module sees it, too, and has to come again: the channel stays this owner's */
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
 * request takes it over as soon as the hardware has stopped. */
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
        if (data != 0u) {                       /* the peripheral asks again, against the rule: whatever the channel makes of it */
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
        CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_OK);     /* and the new owner sees nothing of the last transfer */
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
    /* the unload of the module that was its owner: the channel counts as long as the hardware has not stopped */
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

/* ---- C16, C17: another IP at the address; a derived chip with fewer channels ------------------------------------------ */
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
        /* the consumer that names the missing channel fails, and leaves nothing claimed */
        fresh(1u, DMATEST_DEV | DMATEST_MEM);
        CHECK(kw_dev_state(&kw_dev_dmatest0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dmatest0) == KW_EINVAL);
        CHECK(DMA->state->refs == 0u && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL);
    }
    finish();
}

/* ---- C18, C19: the consumer as dma.h describes it ---------------------------------------------------------------------- */
static struct dmatest_data *consumer(void) { return kw_dev_dmatest0.data; }

/* A world with the consumer, and `units` units waiting for it. */
static void consumer_world(uint32_t variant, uint32_t units)
{
    uint32_t i;

    fresh(variant, DMATEST_DEV);
    CHECK(kw_dev_is_ready(&kw_dev_dmatest0));
    dmadev_shape(&dma_bench_dev, 4u, DMADEV_DEPTH_MAX, dma_bench_dev.threshold);  /* as the driver set it */
    for (i = 0; i < 1024u; i++)
        src[i] = (uint8_t)(i * 11u + (i >> 8) + 3u);
    memset(dst, EMPTY, 1024u);
    CHECK(dmadev_feed(&dma_bench_dev, src, units) == units);
}

static uint32_t fail_unit;
static void fail_there(void *arg)           /* at the first register access of the start: the buffer is mapped */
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
    /* the next operation starts from nothing */
    dma_bench_fail(0u, 0u);
    dma_bench_hold(0);
    dmatest_blind = 0;
    dmadev_shape(&dma_bench_dev, 4u, DMADEV_DEPTH_MAX, dma_bench_dev.threshold);  /* as the driver set it */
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
     * threshold of the peripheral is the burst */
    consumer_world(0u, 35u);
    whole = 35u - 35u % consumer()->burst;
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_ETIMEOUT && left == 4u * (64u - whole));
    CHECK(consumer()->callbacks == 0u && arrived(4u * whole, 320u) && kw_sim_dma_live() == own_maps);
    finish();

    consumer_world(0u, 64u);                /* complete, but nobody has served the interrupt when the time is up */
    dma_bench_hold(1);
    dmatest_blind = 1;
    CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 5000u, &left) == KW_OK && left == 0u);
    dma_bench_hold(0);
    kw_sim_time_advance(100u);
    CHECK(consumer()->callbacks == 0u && arrived(256u, 320u) && kw_sim_dma_live() == own_maps);
    finish();

    consumer_world(0u, 0u);                 /* the peripheral ends the operation */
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
    /* the buffer is the caller's again, and the channel is nobody's */
    CHECK(kw_sim_dma_live() == own_maps && kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL && DMA->state->refs == 1u);
    CHECK(dmadev_feed(&dma_bench_dev, src, 64u) == 64u);        /* the data comes too late: nobody asks for it */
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

/* ---- C20: the burst is what this build has --------------------------------------------------------------------------------- */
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
        /* the same consumer on both builds, with the threshold that fits */
        CHECK(consumer()->burst == kw_dma_burst(DMA, 4u, DMATEST_DEPTH / 2u));
        CHECK(kw_test_read(&kw_dev_dmatest0, dst, 64u, 20000u, &left) == KW_OK && left == 0u && arrived(256u, 320u));
        finish();
    }
}

/* ---- C21: a module that goes ------------------------------------------------------------------------------------------------ */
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
    /* its argument lies in the module; at the first and at the last byte of the block */
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, other_done, module) == KW_OK);
    CHECK(kw_dma_request(DMA, DEV_CHAN, 0u, NULL, (char *)module + sizeof module - 1u) == KW_OK);
    if (third < dma_bench_caps.nchan && third != MEM_CHAN)
        claim(third, 0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(kw_dma_purge(hi, hi + 4u) == 0u && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_DMA_BUSY);
    CHECK(kw_dev_cb_purge(lo, hi) == 2u);                   /* what the module loader calls */
    CHECK(DMA->state->refs == (claimed != 0u) && kw_dma_status(DMA, MEM_CHAN, NULL) == KW_EINVAL);
    CHECK(kw_dma_status(DMA, DEV_CHAN, NULL) == KW_EINVAL && kw_dma_purge(lo, hi) == 0u);
    unmap_both(&b);
    dma_bench_run();
    CHECK(dma_bench_written() == 0u && dma_bench_refused() == 0u);
    if (claimed != 0u)
        works(third, KW_DMA_MEM_TO_MEM);
    /* its callback lies in the module; a free slot that still names it is nobody's */
    CHECK(kw_dma_request(DMA, MEM_CHAN, 0u, other_done, &other) == KW_OK);
    CHECK(kw_dma_purge((uintptr_t)other_done, (uintptr_t)other_done + 2u) == 1u);
    CHECK(kw_dma_purge((uintptr_t)other_done, (uintptr_t)other_done + 2u) == 0u && DMA->state->refs == (claimed != 0u));
    finish();
}

#else
static void test_purge(void) { }
#endif

/* ---- a start, a stop and a release that meet each other ------------------------------------------------------------------------ */
static void test_release(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(MEM_CHAN, 0u);
    b = map_both(256u);
    dma_bench_step(0u);
    CHECK(launch(MEM_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_step(3u);
    CHECK(kw_dma_release(DMA, MEM_CHAN) == KW_OK && DMA->state->refs == 0u);    /* it runs: stopped first */
    unclaim(MEM_CHAN);
    unmap_both(&b);
    dma_bench_run();
    CHECK(cb.calls == 0u && dma_bench_refused() == 0u);
    /* the next owner sees nothing of the last one */
    claim(MEM_CHAN, 0u);
    CHECK(kw_dma_status(DMA, MEM_CHAN, NULL) == KW_OK);
    works(MEM_CHAN, KW_DMA_MEM_TO_MEM);
    finish();
    /* the same without a callback */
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
