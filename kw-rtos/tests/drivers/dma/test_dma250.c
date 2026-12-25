/* The cases of the DMA-250 alone. */
#include <string.h>
#include <kw/dtcfg/dma250.h>
#include "bench_dma250.h"
#include "dma/dma250.h"
#include "dma_suite.h"

#define MODEL   (&bench_dma250)
#define NODE    ((const struct dma250_cfg *)DMA->cfg)
#define DATA    ((struct dma250_data *)DMA->data)
#define CH(n)   (0x1000u + 0x100u * (n))
#define CTXERR  (1u << 20)
#define CHUNK   65280u          /* units of one command */

/* ---- the register accesses of the driver ---- */
struct access { uint32_t off, value; };
static struct access writes[512];
static uint32_t nwrites;

static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg;
    (void)width;
    if (!is_write || addr < KW_DT_DMA0_REG_BASE || addr >= KW_DT_DMA0_REG_BASE + DMA250_MODEL_SIZE)
        return;
    if (nwrites < sizeof writes / sizeof writes[0])
        writes[nwrites] = (struct access){ (uint32_t)(addr - KW_DT_DMA0_REG_BASE), value };
    nwrites++;
}

static void record(void)
{
    nwrites = 0u;
    kw_sim_watch(watch, NULL);
}

/* 1: the driver has written these registers and no others, in this order, since record(). */
static int wrote(const struct access *expected, uint32_t n)
{
    kw_sim_watch(NULL, NULL);
    return nwrites == n && memcmp(writes, expected, n * sizeof *expected) == 0;
}
#define WROTE(...) wrote((const struct access[]){ __VA_ARGS__ }, sizeof((const struct access[]){ __VA_ARGS__ }) / sizeof(struct access))

/* A build whose probe may fail: a new world without the checks of fresh(). */
static void world(uint32_t variant)
{
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    dma_bench_reset(variant);
    kw_stub_reset();
    kw_stub_start();
}

static int copy(uint32_t chan, const struct suite_bus *b, uint32_t at, uint32_t len)
{
    const struct kw_dma_xfer x = { .src = b->src + at, .dst = b->dst + at, .len = len, .width = 4u };

    return kw_dma_start(DMA, chan, &x);
}

/* ---- what a start writes ---- */
static void test_registers(void)
{
    const uint32_t chan = dma_bench_caps.dev_chan, reg = KW_DT_DMADEV0_REG_BASE;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 0u);
    dma_bench_step(0u);
    b = map_both(64u);
    record();
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(WROTE({ CH(1) + 0x0Cu, 0x00200202u }, { CH(1) + 0x10u, b.src }, { CH(1) + 0x18u, b.dst }, { CH(1) + 0x30u, 0x00010001u },
                { CH(1) + 0x28u, 0x000F0C44u }, { CH(1) + 0x2Cu, 0x000F0C44u }, { CH(1) + 0x74u, 0u }, { CH(1) + 0x78u, 0u },
                { CH(1) + 0x08u, 3u }, { CH(1) + 0x20u, 0x00100010u }, { CH(1), 1u }));
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
    record();
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 1u, 1u, 0u) == KW_OK);
    CHECK(WROTE({ CH(1) + 0x4Cu, 0xA00u }, { CH(1) + 0x0Cu, 0x02200200u }, { CH(1) + 0x10u, reg }, { CH(1) + 0x18u, b.dst },
                { CH(1) + 0x30u, 0x00010000u }, { CH(1) + 0x28u, 0xC00u }, { CH(1) + 0x2Cu, 0x000F0C44u }, { CH(1) + 0x74u, 0u },
                { CH(1) + 0x78u, 0u }, { CH(1) + 0x08u, 3u }, { CH(1) + 0x20u, 0x00400040u }, { CH(1), 1u }));
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
    record();
    CHECK(launch(chan, KW_DMA_MEM_TO_DEV, &b, 1u, 0u, 0u) == KW_OK);
    CHECK(WROTE({ CH(1) + 0x50u, 0xA00u }, { CH(1) + 0x0Cu, 0x04200200u }, { CH(1) + 0x10u, b.src }, { CH(1) + 0x18u, reg },
                { CH(1) + 0x30u, 0x00000001u }, { CH(1) + 0x28u, 0x000F0C44u }, { CH(1) + 0x2Cu, 0xC00u }, { CH(1) + 0x74u, 0u },
                { CH(1) + 0x78u, 0u }, { CH(1) + 0x08u, 3u }, { CH(1) + 0x20u, 0x00400040u }, { CH(1), 1u }));
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, KW_DMA_F_DST_FIXED) == KW_OK);
    CHECK(MODEL->ch[1].inc == 0x00000001u && MODEL->ch[1].srccfg == 0x000F0C44u && MODEL->ch[1].dstcfg == 0xC00u);
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, KW_DMA_F_SRC_FIXED) == KW_OK);
    CHECK(MODEL->ch[1].inc == 0x00010000u && MODEL->ch[1].srccfg == 0xC00u && MODEL->ch[1].dstcfg == 0x000F0C44u);
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
    /* the priority is the request number, and there are 16 */
    CHECK(kw_dma_release(DMA, chan) == KW_OK);
    claim(chan, 15u);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, 0u) == KW_OK && MODEL->ch[1].ctrl == 0x002002F0u);
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK && kw_dma_release(DMA, chan) == KW_OK);
    claim(chan, 16u);
    record();
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, 0u) == KW_EINVAL && nwrites == 0u);
    kw_sim_watch(NULL, NULL);
    unmap_both(&b);
    finish();
}

/* No register is trusted to hold what a reset or the last transfer has left in it. */
static void test_poison(void)
{
    const uint32_t chan = dma_bench_caps.dev_chan;
    uint32_t dir;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 2u);
    for (dir = KW_DMA_MEM_TO_MEM; dir <= KW_DMA_DEV_TO_MEM; dir++) {
        dma250_model_poison(MODEL, chan);
        cb_clear();
        b = map_both(256u);
        CHECK(launch(chan, dir, &b, 4u, 1u, 0u) == KW_OK);
        dma_bench_run();
        CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == 256u);
        unmap_both(&b);
        CHECK(dir != KW_DMA_MEM_TO_DEV || dmadev_drain(&dma_bench_dev, dst, 64u) == 64u);
        CHECK(arrived(256u, 320u));
    }
    finish();
}

/* ---- more units than one command holds ---- */
static void test_long(void)
{
    const uint32_t chan = dma_bench_caps.mem_chan, len = 70000u;
    static const uint32_t stops[] = { 1u, CHUNK - 1u, CHUNK, CHUNK + 1u, 69999u };
    uint32_t left = 0u, i, now;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 0u);
    b = map_both(len);
    dma_bench_step(0u);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, 0u) == KW_OK && MODEL->ch[chan].ndst == CHUNK);
    record();
    dma_bench_step(CHUNK - 1u);
    CHECK(kw_dma_status(DMA, chan, &left) == KW_DMA_BUSY && left == len - CHUNK + 1u && nwrites == 0u);
    dma_bench_step(1u);
    CHECK(kw_dma_status(DMA, chan, &left) == KW_DMA_BUSY && left == len - CHUNK && cb.calls == 0u);
    /* only the size is written again: the addresses stand behind the first command */
    CHECK(WROTE({ CH(chan) + 4u, 1u << 16 }, { CH(chan) + 0x20u, 0x12701270u }, { CH(chan), 1u }));
    dma_bench_step(100u);
    CHECK(kw_dma_status(DMA, chan, &left) == KW_DMA_BUSY && left == len - CHUNK - 100u);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK && kw_dma_stop(DMA, chan, &left) == KW_OK && left == 0u);
    unmap_both(&b);
    CHECK(arrived(len, len + 64u));

    /* a stop anywhere; the handler has served the end of the first command, or it has not */
    for (i = 0; i < 2u * (sizeof stops / sizeof stops[0]); i++) {
        b = map_both(len);
        cb_clear();
        dma_bench_step(0u);
        CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, 0u) == KW_OK);
        if (i % 2u != 0u)
            dma_bench_hold(1);
        dma_bench_step(stops[i / 2u]);
        now = dma_bench_written();
        CHECK(now == (i % 2u != 0u && stops[i / 2u] > CHUNK ? CHUNK : stops[i / 2u]));
        CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && len - left == now && (MODEL->ch[chan].status >> 16) == 0u);
        dma_bench_hold(0);
        dma_bench_run();
        CHECK(cb.calls == 0u && dma_bench_written() == now);
        unmap_both(&b);
    }
    finish();
}

/* ---- errors ---- */
#if KW_CFG_DRIVER_DEBUG
#define ERRINFO(v) (DATA->errinfo == (v))
#else
#define ERRINFO(v) 1
#endif
static void test_errors(void)
{
    const uint32_t chan = dma_bench_caps.mem_chan;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 0u);
    b = map_both(256u);
    dma_bench_fail(b.dst + 64u, 4u);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_EIO && ERRINFO(1u) && MODEL->ch[chan].enabled == 0u && MODEL->ch[chan].errinfo == 0u);
    dma_bench_fail(0u, 0u);
    dma250_model_cfgerr(MODEL);
    cb_clear();
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_EIO && ERRINFO(0x02000002u) && MODEL->ch[chan].enabled == 0u);
    /* an error in the second command of a transfer */
    unmap_both(&b);
    b = map_both(70000u);
    dma_bench_fail(b.src + CHUNK + 5u, 1u);
    cb_clear();
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_EIO);
    dma_bench_fail(0u, 0u);
    unmap_both(&b);
    finish();
}

/* ---- the context memory ---- */
static void test_context(void)
{
    struct kw_device dev = *DMA;
    struct dma250_cfg cfg = *NODE;
    uint32_t i, set = 0u;

    world(0u);
    kw_sim_time_advance(1u);
    CHECK(kw_dev_is_ready(DMA));
    if (cfg.ctx_base == 0u) {
        CHECK(MODEL->context_writes == 0u && bench_dma250_context.nwritten == 0u);
    } else {
        CHECK(MODEL->context_writes == 1u && MODEL->cntxbase == 0x28000u);         /* as in dma250.overlay.dts */
        for (i = 0; i < RAM_MODEL_SIZE; i++)
            set += bench_dma250_context.byte[i] != 0xA5u;
        CHECK(bench_dma250_context.nwritten == 64u * 32u && set == 64u * 32u && bench_dma250_context.nread == 0u);
        /* one byte is missing */
        dev.cfg = &cfg;
        cfg.ctx_size = 64u * 32u - 1u;
        CHECK(dma250_hw_init(&dev) == KW_EINVAL && MODEL->context_writes == 1u);
        cfg.ctx_size++;
        CHECK(dma250_hw_init(&dev) == KW_OK);
        /* the RAM is not there: a derived chip with less of it that has kept the address */
        world(DMA250_NO_CONTEXT_RAM);
        CHECK(kw_dev_is_ready(DMA));
        for (i = 0; i < 2u; i++) {
            struct suite_bus b;

            claim(dma_bench_caps.mem_chan, 0u);
            b = map_both(64u);
            CHECK(launch(dma_bench_caps.mem_chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
            dma_bench_run();
            CHECK(cb.calls == 1u && cb.status == KW_EIO && dma_bench_written() == 0u);
            unmap_both(&b);
            CHECK(kw_dma_release(DMA, dma_bench_caps.mem_chan) == KW_OK);
        }
    }
    CHECK(kw_sim_violations == 0u);
}

/* ---- the clock ---- */
#define GATED(on) (NODE->res.clk.dev == NULL || bench_dma250_clock() == (on))
static void test_clock(void)
{
    struct kw_device dev = *DMA;
    struct dma250_cfg cfg = *NODE;

    fresh(0u, 0u);
    CHECK(GATED(1) && kw_pm_suspend() == KW_OK && GATED(0) && MODEL->ctrl == 0u);
    CHECK(kw_pm_resume() == 0 && GATED(1) && MODEL->ctrl == 0x80000001u);
    if (NODE->res.clk.dev != NULL) {            /* a clock that does not exist */
        dev.cfg = &cfg;
        cfg.res.clk.id = 7u;
        dma_bench_fault(DMA_FAULT_NONE, 0u);
        CHECK(dma250_hw_init(&dev) == KW_EINVAL && dma_bench_accesses() == 0u);
    }
    finish();
    CHECK(GATED(0));
}

/* ---- what the probe finds ---- */
static void test_probe(void)
{
    struct suite_bus b;
    uint32_t chan;

    fresh(DMA250_BOOTED, 0u);
    CHECK(MODEL->ch[0].enabled == 0u && MODEL->ctrl == 0x80000001u && MODEL->ch[0].chcfg == 1u << 17 && MODEL->ch[3].chcfg == 1u << 17);
    claim(0u, 0u);
    finish();
    CHECK(MODEL->ctrl == 0u);
    fresh(DMA250_OTHER_REVISION, 0u);
    finish();
    world(DMA250_TRUSTZONE);
    CHECK(kw_dev_error(DMA) == KW_ENOTSUP && dma_bench_writes() == 0u && GATED(0));
    world(DMA250_OTHER_PRODUCT);
    CHECK(kw_dev_error(DMA) == KW_ENODEV && dma_bench_writes() == 0u && GATED(0));
    world(DMA250_NEVER_STOPS);
    CHECK(kw_dev_error(DMA) == KW_EIO && MODEL->context_writes == 0u && kw_sim_violations == 0u && GATED(0));
    /* an earlier image has used every channel, also those that this one has no slot for: no line stays up */
    fresh(DMA250_LEFT_FLAGS, 0u);
    for (chan = 0u; chan < MODEL->nchan; chan++)
        CHECK((MODEL->ch[chan].status & 0x000F0000u) == 0u);
    CHECK(dma_bench_line() == 0 && kw_irq_spurious == 0u);
    finish();
    /* a context error from before: the first transfer works */
    fresh(DMA250_STALE_ERROR, 0u);
    claim(0u, 0u);
    b = map_both(64u);
    CHECK((MODEL->status & CTXERR) == 0u && copy(0u, &b, 0u, 64u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK);
    unmap_both(&b);
    finish();
}

/* ---- the hardware is faster or slower than the driver ---- */
static void test_pace(void)
{
    const uint32_t chan = dma_bench_caps.mem_chan;
    uint32_t mode, len;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 0u);
    for (mode = 0u; mode < 4u; mode++) {
        dma250_model_eager(MODEL, (int)(mode & 1u));
        dma250_model_done_early(MODEL, (int)(mode >> 1));
        for (len = 4u; len <= 70000u; len += 69996u) {
            cb_clear();
            b = map_both(len);
            CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, 0u) == KW_OK);
            dma_bench_run();
            CHECK(cb.calls == 1u && cb.status == KW_OK && MODEL->ch[chan].enabled == 0u);
            unmap_both(&b);
            CHECK(arrived(len, len + 64u));
        }
    }
    /* a command that has raised DONE and does not end */
    dma250_model_eager(MODEL, 0);
    b = map_both(64u);
    cb_clear();
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_step(1u);
    dma250_model_done_early(MODEL, 0);
    MODEL->ch[chan].status |= 0x00010001u;
    kw_sim_time_advance(1u);
    CHECK(cb.calls == 1u && cb.status == KW_EIO && MODEL->ch[chan].enabled == 0u);
    unmap_both(&b);
    /* The same, and the channel does not confirm the stop: it may still use the buffers, so nobody is told that it has
     * ended. The stop of the consumer meets the same, until the hardware gives in. */
    b = map_both(64u);
    cb_clear();
    dma_bench_step(0u);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_step(1u);
    dma_bench_stuck(1);
    MODEL->ch[chan].status |= 0x00010001u;
    kw_sim_time_advance(1u);
    CHECK(cb.calls == 0u && kw_dma_status(DMA, chan, NULL) == KW_DMA_BUSY && kw_dma_stop(DMA, chan, NULL) == KW_ETIMEOUT);
    dma_bench_stuck(0);
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK && cb.calls == 0u && dma_bench_written() == 4u);
    unmap_both(&b);
    /* a channel that somebody else has switched on is left alone */
    b = map_both(64u);
    MODEL->ch[chan].enabled = 1;
    record();
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_EBUSY && nwrites == 0u);
    kw_sim_watch(NULL, NULL);
    MODEL->ch[chan].enabled = 0;
    unmap_both(&b);
    finish();
}

/* ---- a second transfer does not wait for its turn with the channel number ---- */
static void test_channels(void)
{
    const uint32_t last = dma_bench_caps.nchan - 1u;
    uint32_t left = 1u;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(0u, 0u);
    claim(last, 15u);
    b = map_both(512u);
    dma_bench_step(0u);
    CHECK(copy(0u, &b, 0u, 256u) == KW_OK);
    record();
    CHECK(copy(last, &b, 256u, 256u) == KW_OK && nwrites == 11u && writes[10].off == CH(last) && writes[0].value == 0x002002F2u);
    kw_sim_watch(NULL, NULL);
    dma_bench_step(64u);
    CHECK(kw_dma_status(DMA, last, NULL) == KW_OK && kw_dma_status(DMA, 0u, &left) == KW_DMA_BUSY && left == 256u && cb.calls == 1u);
    dma_bench_run();
    CHECK(cb.calls == 2u);
    unmap_both(&b);
    CHECK(arrived(512u, 576u));
    finish();
}

/* ---- an error of the context memory ---- */
static uint32_t frame_writes_before;            /* writes to a channel frame while the unit's flag was still set */
static void order(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg;
    (void)width;
    (void)value;
    if (is_write && addr >= KW_DT_DMA0_REG_BASE + 0x1000u && addr < KW_DT_DMA0_REG_BASE + 0x3000u && (MODEL->status & CTXERR) != 0u)
        frame_writes_before++;
}

/* Channel 0 copies in one command, channel 1 waits for the peripheral, channel 2 is in the first of two commands. */
static struct suite_bus three(void)
{
    struct suite_bus b;

    fresh(0u, 0u);
    claim(0u, 0u);
    claim(1u, 0u);
    claim(2u, 0u);
    dma_bench_step(0u);
    b = map_both(4u * 70000u);
    CHECK(launch(2u, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(copy(0u, &b, 0u, 256u) == KW_OK);
    CHECK(kw_dma_start(DMA, 1u, &(struct kw_dma_xfer){ .src = KW_DT_DMADEV0_REG_BASE, .dst = b.dst, .len = 64u, .width = 4u,
                                                      .dir = KW_DMA_DEV_TO_MEM }) == KW_OK);
    return b;
}

static void three_end(const struct suite_bus *b)
{
    uint32_t chan;

    for (chan = 0; chan < 3u; chan++)
        CHECK(MODEL->ch[chan].enabled == 0u);
    CHECK((MODEL->status & CTXERR) == 0u && dma_bench_line() == 0);
    cb_clear();
    for (chan = 0; chan < 3u; chan++)
        CHECK(copy(chan, b, 256u * chan, 256u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 3u && cb.status == KW_OK);
    unmap_both(b);
    finish();
}

static void test_context_error(void)
{
    uint32_t hit, chan, left = 0x5A5Au;
    struct suite_bus b;

    for (hit = 0; hit < 3u; hit++) {
        b = three();
        frame_writes_before = 0u;
        kw_sim_watch(order, NULL);
        dma250_model_ctxerr(MODEL, hit);
        kw_sim_time_advance(2u);
        kw_sim_watch(NULL, NULL);
        CHECK(cb.calls == 3u && cb.status == KW_EIO && frame_writes_before == 0u);
        for (chan = 0; chan < 3u; chan++)
            CHECK(kw_dma_status(DMA, chan, NULL) == KW_EIO);
        three_end(&b);
    }
    /* A context error invalidates the other channels even when their stops finish after the handler. */
    b = three();
    dma_bench_stuck(1);
    dma250_model_ctxerr(MODEL, 0u);
    kw_sim_time_advance(2u);
    CHECK(cb.calls == 1u && cb.status == KW_EIO);
    CHECK(kw_dma_stop(DMA, 1u, &left) == KW_ETIMEOUT);
    dma_bench_stuck(0);
    for (chan = 1; chan < 3u; chan++)
        CHECK(kw_dma_stop(DMA, chan, &left) == KW_EIO && left == 0x5A5Au);
    three_end(&b);
    /* A stop that is not confirmed, before the handler: an error stays pending for the next one. DONE is dropped: the handler
     * must not start the second command of channel 2. */
    b = three();
    dma_bench_hold(1);
    dma_bench_stuck(1);
    MODEL->ch[0].status |= 0x00020002u;
    MODEL->ch[2].status |= 0x00010001u;
    CHECK(kw_dma_stop(DMA, 0u, &left) == KW_ETIMEOUT && kw_dma_stop(DMA, 2u, &left) == KW_ETIMEOUT);
    dma_bench_stuck(0);
    CHECK(kw_dma_stop(DMA, 0u, &left) == KW_EIO && left == 0x5A5Au);
    dma_bench_hold(0);
    kw_sim_time_advance(2u);
    CHECK(cb.calls == 0u && kw_dma_stop(DMA, 2u, &left) == KW_OK && left == 4u * 70000u);
    CHECK(kw_dma_stop(DMA, 1u, NULL) == KW_OK);
    left = 0x5A5Au;
    three_end(&b);
    /* A stop comes before the handler, on the channel with the only interrupt: the others still learn of it. */
    b = three();
    dma_bench_hold(1);
    dma250_model_ctxerr(MODEL, 1u);
    kw_sim_time_advance(2u);
    CHECK(kw_dma_stop(DMA, 1u, &left) == KW_EIO && left == 0x5A5Au && cb.calls == 0u);
    CHECK(copy(1u, &b, 0u, 64u) == KW_EIO);             /* it would be stopped at once, and nobody would know */
    CHECK(kw_dma_stop(DMA, 0u, &left) == KW_EIO);       /* stopped by the error: what it shows is not to be trusted */
    dma_bench_hold(0);
    CHECK(cb.calls == 1u && kw_dma_status(DMA, 2u, NULL) == KW_EIO);
    three_end(&b);
    /* nobody else runs, and nobody has served the interrupt: the next transfer works */
    b = three();
    dma_bench_hold(1);
    dma250_model_ctxerr(MODEL, 0u);
    kw_sim_time_advance(2u);
    for (chan = 0; chan < 3u; chan++)
        CHECK(kw_dma_stop(DMA, chan, NULL) == KW_EIO);
    CHECK(copy(0u, &b, 0u, 64u) == KW_OK && (MODEL->status & CTXERR) == 0u);
    CHECK(kw_dma_wait(DMA, 0u, 100u) == KW_ETIMEOUT);   /* the budget is 0; no error */
    dma_bench_hold(0);
    three_end(&b);
    /* the driver goes with the error pending: the next one finds a clean controller */
    b = three();
    dma_bench_hold(1);
    dma250_model_ctxerr(MODEL, 0u);
    kw_sim_time_advance(2u);
    for (chan = 0; chan < 3u; chan++)
        CHECK(kw_dma_stop(DMA, chan, NULL) == KW_EIO);
    unmap_both(&b);
    finish();
    CHECK((MODEL->status & CTXERR) == 0u);
    for (chan = 0; chan < 3u; chan++)
        CHECK((MODEL->ch[chan].status & 0x000F0000u) == 0u);
}

/* ---- requests of a peripheral ---- */
static void test_blocks(void)
{
    const uint32_t chan = dma_bench_caps.dev_chan;
    uint32_t left = 0u, burst;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 0u);
    b = map_both(4u * 100u);
    if ((NODE->flags & DMA250_F_TRIG_BLOCKS) == 0u) {
        CHECK(kw_dma_burst(DMA, 4u, 8u) == 1u && launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 8u, 0u) == KW_EINVAL);
        unmap_both(&b);
        finish();
        return;
    }
    for (burst = 1u; burst <= 128u; burst *= 2u) {
        CHECK(kw_dma_burst(DMA, 4u, burst) == burst);
        dma_bench_step(0u);
        CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, burst, 0u) == KW_OK && MODEL->ch[chan].srctrig == (0xA00u | (burst - 1u) << 16));
        CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
        CHECK(launch(chan, KW_DMA_MEM_TO_DEV, &b, 4u, burst, 0u) == KW_OK && MODEL->ch[chan].dsttrig == (0xA00u | (burst - 1u) << 16));
        CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK);
    }
    /* 8 units for a request: 11 units in the FIFO are one block, and three that wait */
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 8u, 0u) == KW_OK);
    dmadev_shape(&dma_bench_dev, 4u, 16u, 8u);
    CHECK(dmadev_feed(&dma_bench_dev, src, 11u) == 11u);
    dma_bench_run();
    CHECK(kw_dma_status(DMA, chan, &left) == KW_DMA_BUSY && left == 4u * 92u);
    CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left == 4u * 92u);
    /* a peripheral that asks for single units only gets nothing while a whole block is left */
    dma250_model_single_only(MODEL, 1);
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 8u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left == b.len);
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && kw_dma_stop(DMA, chan, &left) == KW_OK && left == 0u);
    unmap_both(&b);
    finish();
}

static void test_no_triggers(void)
{
    const uint32_t chan = dma_bench_caps.dev_chan;
    struct suite_bus b;

    fresh(DMA250_NO_TRIGGERS, 0u);
    claim(chan, 0u);
    b = map_both(64u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, 0u) == KW_ENOTSUP && launch(chan, KW_DMA_MEM_TO_DEV, &b, 4u, 1u, 0u) == KW_ENOTSUP);
    CHECK(dma_bench_accesses() == 0u);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK);
    unmap_both(&b);
    finish();
}

/* ---- rings ---- */
#if KW_CFG_DMA_CYCLIC
static void test_ring_registers(void)
{
    const uint32_t chan = dma_bench_caps.dev_chan;
    uint32_t round, left;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 0u);
    b = map_both(CHUNK + 1u);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 1u, 0u, KW_DMA_F_CYCLIC) == KW_EINVAL);      /* more than one command */
    unmap_both(&b);
    b = map_both(256u);
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    CHECK(MODEL->ch[chan].autocfg == 0x00010000u && (MODEL->ch[chan].ctrl & 0x007C0000u) == 0x007C0000u);
    for (round = 1u; round <= 5u; round++) {
        dma_bench_run();                        /* launch() has filled the first round */
        CHECK(cb.calls == round && kw_dma_status(DMA, chan, &left) == KW_DMA_BUSY && left == 256u);
        CHECK(dmadev_feed(&dma_bench_dev, src, 64u) == 64u);
    }
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK && cb.calls == 5u);
    unmap_both(&b);
    finish();
}
#else
static void test_ring_registers(void) { }
#endif

/* Widths above that of the bus: the driver refuses them, the hardware would only say so after the first request. */
static void test_width(void)
{
    struct suite_bus b;

    fresh(1u, 0u);
    claim(dma_bench_caps.dev_chan, 0u);
    b = map_both(64u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    CHECK(launch(dma_bench_caps.dev_chan, KW_DMA_MEM_TO_MEM, &b, 8u, 0u, 0u) == KW_EINVAL && dma_bench_accesses() == 0u);
    unmap_both(&b);
    finish();
}

void dma_bench_extra(void)
{
    test_registers();
    test_poison();
    test_long();
    test_errors();
    test_failed_resume_remove();
    test_context();
    test_clock();
    test_probe();
    test_pace();
    test_channels();
    test_context_error();
    test_blocks();
    test_no_triggers();
    test_ring_registers();
    test_width();
}
