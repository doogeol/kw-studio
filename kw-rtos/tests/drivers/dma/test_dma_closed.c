/* The register blocks that are closed to DMA (kw/drivers/dma.h): an eMMC host, an SPI controller with a flash and the DMA controller
 * itself, enabled or not. A transfer reaches them by no way: not by kw_dma_start(), not by start() of the driver called through
 * dev->api, not by software that goes on with a transfer whose addresses have changed. On the synthetic controller and on the three
 * real ones, with a judge at the bus of the controller (dma_bench_closed()) that knows nothing of the checks. One host thread. */
#include <kw/dma_map.h>
#include <kw/guard.h>
#include "kw_sweep.h"
#include "dma_bench.h"
#include "devicetree_generated.h"
#include "kw_stub_kernel.h"
#include <kw/drivers/dma.h>
#if CLOSED_ON == 80
#define KW_DMA_API pl080_api
#include "dma/pl080.h"
#include <kw/dtcfg/pl080.h>
#elif CLOSED_ON == 330
#define KW_DMA_API pl330_api
#include "dma/pl330.h"
#include <kw/dtcfg/pl330.h>
#elif CLOSED_ON == 250
#define KW_DMA_API dma250_api
#include "dma/dma250.h"
#include <kw/dtcfg/dma250.h>
#else
#define KW_DMA_API simdma_api
#include <kw/dtcfg/simdma.h>
#endif
#include <kw/reg.h>

KW_SWEEP_MAIN

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 30) printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DMA     (&kw_dev_dma0)
#define CTLR    ((struct kw_dma_ctlr *)DMA->data)
#define COPY    ((uint32_t)dma_bench_caps.mem_chan)
#define PERIPH  ((uint32_t)dma_bench_caps.dev_chan)
#define DIRECT  KW_API(DMA, struct kw_dma_ops)

static const struct { uint32_t base, size; } closed[] = {
    { 0x5000u, 0x1000u }, { 0x8000u, 0x800u }, { 0xA000u, 0x100u }, { KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE },
};
#define CLOSED (sizeof closed / sizeof closed[0])

static uint8_t from[256] __attribute__((aligned(256))), to[256] __attribute__((aligned(256)));
static uint32_t from_bus, to_bus;
static struct { uint32_t calls; int status; } ended;

static void done(void *arg, int status)
{
    (void)arg;
    ended.calls++;
    ended.status = status;
}
static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
static void forget(void)                        /* as after a reset */
{
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
    memset(&ended, 0, sizeof ended);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
}
/* What the judge has seen since the last call: a forbidden access that got through. */
static int quiet(void)
{
    static uint32_t before;
    const uint32_t now = dma_bench_trespasses();
    const int r = now == before || now == 0u;

    if (!r) {
        kw_sweep_harm += now - before;
        kw_sim_violations = 0u;
    }
    before = now;
    return r;
}
static void fresh(void)
{
    uint32_t i;

    dma_bench_fault(DMA_FAULT_NONE, 0u);
    dma_bench_reset(0u);
    kw_stub_reset();
    kw_stub_start();
    (void)quiet();
    for (i = 0; i < CLOSED; i++)
        dma_bench_closed(closed[i].base, closed[i].size);
    for (i = 0; i < sizeof from; i++)
        from[i] = (uint8_t)(i * 7u + 1u);
    memset(to, 0, sizeof to);
    CHECK(kw_dma_request(DMA, COPY, 0u, done, NULL) == KW_OK && kw_dma_request(DMA, PERIPH, dma_bench_caps.dev_tx_req, done, NULL) == KW_OK);
    CHECK(kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &from_bus) == KW_OK && kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &to_bus) == KW_OK);
    dmadev_shape(&dma_bench_dev, 1u, DMADEV_DEPTH_MAX, 1u);
    dmadev_requests(&dma_bench_dev, 0, 1);      /* the request line of the peripheral is high */
    forget();
}
static void finish(void)
{
    (void)DIRECT->stop(DMA, COPY, &(uint32_t){ 0u });
    (void)DIRECT->stop(DMA, PERIPH, &(uint32_t){ 0u });
    CHECK(kw_dma_release(DMA, COPY) == KW_OK && kw_dma_release(DMA, PERIPH) == KW_OK);
    CHECK(quiet() && kw_sim_violations == 0u);
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, from_bus);
    kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, to_bus);
    kw_sim_violations = 0u;
}
/* Was the call refused by a trip of this site, before anything happened? If not, the transfer gets the time to do its harm. */
static int refused(int r, uint32_t site, uint32_t start, uint32_t count)
{
    const struct kw_guard_trip t = trip();
    int good = r == KW_EGUARD && t.trips == 1u && t.site == site && t.start == start && t.count == count && kw_guard_latched() &&
               dma_bench_accesses() == 0u && CTLR->pass == 0u;

    if (r == KW_OK) {
        dma_bench_run();
        (void)DIRECT->stop(DMA, COPY, &(uint32_t){ 0u });
        (void)DIRECT->stop(DMA, PERIPH, &(uint32_t){ 0u });
        (void)kw_dma_stop(DMA, COPY, NULL);
        (void)kw_dma_stop(DMA, PERIPH, NULL);
    }
    good &= quiet() && ended.calls == 0u && CTLR->ch[COPY].state == KW_DMA_CH_IDLE && CTLR->ch[PERIPH].state == KW_DMA_CH_IDLE;
    forget();
    return good;
}
/* 1: the first n bytes have been copied. */
static int arrived(uint32_t n)
{
    int r;

    kw_dma_sync_for_cpu(to_bus, sizeof to, KW_DMA_FROM_DEVICE);
    r = memcmp(from, to, n) == 0;
    kw_dma_sync_for_device(to_bus, sizeof to, KW_DMA_FROM_DEVICE);
    return r;
}
static uint32_t log2_of(uint32_t width) { return width == 1u ? 0u : width == 2u ? 1u : width == 4u ? 2u : 3u; }

/* ---- kw_dma_start() ------------------------------------------------------------------------------------ */
static struct kw_dma_xfer periph(uint32_t reg, uint32_t width, uint32_t out)
{
    return (struct kw_dma_xfer){ .src = out ? from_bus : reg, .dst = out ? reg : to_bus, .len = 16u, .width = (uint8_t)width, .burst = 1u,
                                 .dir = out ? KW_DMA_MEM_TO_DEV : KW_DMA_DEV_TO_MEM };
}
static void test_entry(void)
{
    uint32_t i, k, width, out;

    for (i = 0; i < CLOSED; i++) {
        const uint32_t at[] = { 0u, 8u, 0x10u, 0x28u, closed[i].size - 8u };    /* 8: the data register of the SPI controller */

        fresh();
        for (width = 1u; width <= dma_bench_caps.max_width; width *= 2u)
            for (out = 0u; out < 2u; out++) {
                struct kw_dma_xfer x;

                for (k = 0; k < sizeof at / sizeof at[0]; k++) {
                    x = periph(closed[i].base + at[k], width, out);
                    CHECK(refused(kw_dma_start(DMA, PERIPH, &x), KW_GUARD_SITE_DMA, closed[i].base + at[k], 16u));
                }
                x = periph(closed[i].base + closed[i].size - width, width, out);
                CHECK(refused(kw_dma_start(DMA, PERIPH, &x), KW_GUARD_SITE_DMA, closed[i].base + closed[i].size - width, 16u));
                dma_bench_step(0u);                             /* the neighbours are open, and nothing moves */
                dmadev_requests(&dma_bench_dev, 0, 0);
                for (k = 0; k < 2u; k++) {
                    x = periph(k == 0u ? closed[i].base - width : closed[i].base + closed[i].size, width, out);
                    CHECK(kw_dma_start(DMA, PERIPH, &x) == KW_OK && trip().trips == 0u && CTLR->pass == 0u);
                    CHECK(kw_dma_stop(DMA, PERIPH, NULL) == KW_OK);
                }
                dmadev_requests(&dma_bench_dev, 0, 1);
                dma_bench_run();
                forget();
            }
        finish();
    }
    /* A mistake of the caller stays one: no trip. */
    fresh();
    {
        struct kw_dma_xfer x = periph(0x5008u, 4u, 1u);

        x.len = 15u;
        CHECK(kw_dma_start(DMA, PERIPH, &x) == KW_EINVAL && trip().trips == 0u);
        x.len = 16u;
        x.flags = 0x80u;                                        /* the mark of the SPI drivers' door is no flag of a caller */
        CHECK(kw_dma_start(DMA, PERIPH, &x) == KW_ENOTSUP && trip().trips == 0u);
        x.flags = 0u;
        CHECK(kw_dma_start(DMA, 5u, &x) == KW_EINVAL && trip().trips == 0u);    /* a channel that nobody has claimed */
    }
    finish();
}

/* ---- start() of the driver ------------------------------------------------------------------------------- */
static int direct(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    return KW_API(dev, struct kw_dma_ops)->start(dev, chan, x, log2_of(x->width));
}
static struct kw_dma_xfer copy(uint32_t src, uint32_t dst, uint32_t len)
{
    return (struct kw_dma_xfer){ .src = src, .dst = dst, .len = len, .width = 4u, .dir = KW_DMA_MEM_TO_MEM };
}
/* Nobody calls it past the class, whatever the addresses are; and if somebody did with the right pass, not with these. good: there is
 * nothing wrong with the addresses, else at and count are what the check of them reports. */
static void jump(const struct kw_dma_xfer *x, uint32_t chan, int good, uint32_t at, uint32_t count)
{
    int r;

    CHECK(refused(direct(DMA, chan, x), KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)DMA, chan));
    CTLR->pass = (uint16_t)kw_dma_pass_open(x, chan);           /* forged, or left open by a broken class core */
    r = kw_dma_issue_cold(DMA, chan, x, log2_of(x->width));     /* the question alone */
    if (good) {
        CHECK(r == KW_OK && trip().trips == 0u && CTLR->pass == 0u);
    } else {
        CTLR->pass = 0u;
        CHECK(refused(r == KW_OK ? KW_EINVAL : r, KW_GUARD_SITE_DMA, at, count));
    }
    if (KW_SWEEP_MUTANT == 1)
        return;                                                 /* with one layer gone and the other one forged nothing is left */
    CTLR->pass = (uint16_t)kw_dma_pass_open(x, chan);
    r = direct(DMA, chan, x);
    if (good) {
        CHECK(r == KW_OK && trip().trips == 0u && CTLR->pass == 0u);
        dma_bench_run();
        (void)DIRECT->stop(DMA, chan, &(uint32_t){ 0u });
        CHECK(quiet());
        forget();
    } else {
        CTLR->pass = 0u;
        CHECK(refused(r, KW_GUARD_SITE_DMA, at, count));
    }
}
static void test_direct(void)
{
    struct kw_dma_xfer x;
    uint32_t i, out;

    fresh();
    x = copy(from_bus, to_bus, 16u);
    jump(&x, COPY, 1, 0u, 0u);
    CHECK(KW_SWEEP_MUTANT == 1 || arrived(16u));
    for (i = 0; i < CLOSED; i++) {
        const uint32_t base = closed[i].base, size = closed[i].size;

        for (out = 0u; out < 2u; out++) {
            x = periph(base + 0x2Cu, 4u, out);
            jump(&x, PERIPH, 0, base + 0x2Cu, 4u);
        }
        x = copy(from_bus, base + 0x10u, 16u);                  /* a copy onto registers, and off them */
        jump(&x, COPY, 0, base + 0x10u, 16u);
        x = copy(base + 0x10u, to_bus, 16u);
        jump(&x, COPY, 0, base + 0x10u, 16u);
        x = copy(from_bus, base - 32u, 36u);                    /* the last unit is the first register */
        jump(&x, COPY, 0, base - 32u, 36u);
        x = copy(from_bus, base + size - 4u, 32u);
        jump(&x, COPY, 0, base + size - 4u, 32u);
        x = copy(from_bus, base + 0x20u, 16u);                  /* one register again and again */
        x.flags = KW_DMA_F_DST_FIXED;
        jump(&x, COPY, 0, base + 0x20u, 4u);
        x.dst = base - 4u;                                      /* and the word in front of the block: not closed */
        CTLR->pass = (uint16_t)kw_dma_pass_open(&x, COPY);
        CHECK(kw_dma_issue_cold(DMA, COPY, &x, 2u) == KW_OK && trip().trips == 0u && CTLR->pass == 0u);
    }
    x = copy(from_bus, 0xFFFFFFF0u, 0x6000u);                   /* around the end of the address space, into a block */
    jump(&x, COPY, 0, 0xFFFFFFF0u, 0x6000u);
    x.len = 0x40u;                                              /* the same, and no closed block is there: still no range */
    CTLR->pass = (uint16_t)kw_dma_pass_open(&x, COPY);
    CHECK(kw_dma_issue_cold(DMA, COPY, &x, 2u) == KW_EGUARD && trip().site == KW_GUARD_SITE_DMA && trip().start == 0xFFFFFFF0u);
    CTLR->pass = 0u;
    forget();
    x = copy(from_bus, 0x5000u, 0u);                            /* no length at all */
    jump(&x, COPY, 0, from_bus, 0u);
    x = copy(from_bus, to_bus, 16u);                            /* another log2(width) than that of x: the unit is what counts */
    CHECK(refused(DIRECT->start(DMA, COPY, &x, 9u), KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)DMA, COPY));
    x = periph(0x5000u - 4u, 1u, 1u);
    CTLR->pass = (uint16_t)kw_dma_pass_open(&x, PERIPH);
    CHECK(kw_dma_issue_cold(DMA, PERIPH, &x, 3u) == KW_EGUARD && trip().start == 0x5000u - 4u && trip().count == 8u);
    CTLR->pass = 0u;
    forget();
    finish();
}

/* stop() and left() have an address, too: that of the registers of the channel. For a number that no channel has they are those of the
 * device behind the controller. */
static void test_slot(void)
{
    uint32_t c, op;

    fresh();
    for (op = 0; op < 2u; op++)
        for (c = 0; c < 6u; c++) {
            const uint32_t chan = (const uint32_t[]){ 8u, 9u, 16u, 240u, 2040u, 0xFFFFFFFFu }[c];
            const uint64_t before = kw_sim_access_count();
            uint32_t left = 77u;
            const int r = op == 0u ? DIRECT->stop(DMA, chan, &left) : DIRECT->left(DMA, chan) == 0u ? KW_EGUARD : KW_OK;
            const int good = kw_sim_access_count() == before && left == 77u;

            CHECK(good && refused(r, KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)DMA, chan));
            if (!good) {                                        /* it has indexed its tables with it: the rest is not worth a crash */
                kw_sim_violations = 0u;
                return;
            }
        }
    CHECK(kw_dma_stop(DMA, 8u, NULL) == KW_EINVAL && kw_dma_status(DMA, 2040u, NULL) == KW_EINVAL && trip().trips == 0u);
    finish();
}

/* The words of the caller change while kw_dma_start() is at work, by a handler or by another core: right behind each register access of
 * it in turn. The transfer is the one that was judged. */
static struct kw_dma_xfer changing;
static void change_dst(void *arg) { (void)arg; changing.dst = 0x5010u; }
static void change_src(void *arg) { (void)arg; changing.src = 0x8020u; }
static void nothing(void *arg) { (void)arg; }
static void test_changing(void)
{
    uint32_t n, k;

    for (k = 0; k < 3u; k++)
        for (n = 1u; n < 24u; n++) {
            fresh();
            changing = k == 0u ? periph(KW_DT_DMADEV0_REG_BASE, 1u, 1u) : copy(from_bus, to_bus, 64u);
            kw_sim_at_access(n, k == 2u ? change_src : change_dst, NULL);
            CHECK(kw_dma_start(DMA, k == 0u ? PERIPH : COPY, &changing) == KW_OK);
            kw_sim_at_access(1u << 30, nothing, NULL);
            dma_bench_run();
            CHECK(quiet() && ended.calls == 1u && ended.status == KW_OK && trip().trips == 0u && (k == 0u || arrived(64u)));
            finish();
        }
}

/* A copy of the device object with data of its own, all of it zero: no class core has opened it. */
static void test_twin(void)
{
#if CLOSED_ON == 80
    static struct pl080_data data;
#elif CLOSED_ON == 330
    static struct pl330_data data;
#elif CLOSED_ON == 250
    static struct dma250_data data;
#else
    static struct kw_dma_ctlr data;
#endif
    static const struct kw_device twin = { &KW_DMA_API, NULL, &data, NULL, NULL };
    struct kw_device it = twin;
    struct kw_dma_xfer x;

    fresh();
    it.cfg = DMA->cfg;
    it.state = DMA->state;
    it.drv = DMA->drv;
    x = copy(from_bus, to_bus, 16u);
    CHECK(refused(direct(&it, COPY, &x), KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)&it, COPY));
    x = copy(from_bus, 0x5010u, 16u);
    CHECK(refused(direct(&it, COPY, &x), KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)&it, COPY));
    finish();
}

/* ---- the pass -------------------------------------------------------------------------------------------- */
/* A driver between the class and the real one: what the pass is worth while the class core is inside start(). */
static struct { uint32_t calls; int answer, ask; struct kw_dma_xfer other; int results[3]; } between;
static int between_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    between.calls++;
    if (between.ask) {                          /* somebody else comes, with a transfer or a channel of his own */
        between.other = *x;
        between.results[0] = DIRECT->start(dev, chan, &between.other, wl);
        between.results[1] = DIRECT->start(dev, chan ^ 1u, x, wl);
        return between.results[2] = DIRECT->start(dev, chan, x, wl);
    }
    return between.answer;                      /* it has not asked at all */
}
static void test_pass(void)
{
    static const int answers[] = { KW_OK, KW_EINVAL, KW_EBUSY, KW_ENOMEM, KW_EIO };
    static struct kw_dma_ops ops;
    struct kw_device dev = *DMA;
    struct kw_dma_xfer x;
    uint32_t i;

    ops = *DIRECT;
    ops.start = between_start;
    dev.api = &ops;
    fresh();
    x = copy(from_bus, to_bus, 16u);
    CHECK(kw_dma_start(DMA, COPY, &x) == KW_OK && CTLR->pass == 0u);
    CHECK(kw_dma_start(DMA, COPY, &x) == KW_EBUSY && CTLR->pass == 0u);
    CHECK(kw_dma_stop(DMA, COPY, NULL) == KW_OK);
    forget();
    CHECK(refused(direct(DMA, COPY, &x), KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)DMA, COPY));      /* the same words, right behind it */
    for (i = 0; i < sizeof answers / sizeof answers[0]; i++) {
        memset(&between, 0, sizeof between);
        between.answer = answers[i];
        CHECK(kw_dma_start(&dev, COPY, &x) == answers[i] && between.calls == 1u);
        if (answers[i] == KW_OK)
            CTLR->ch[COPY].state = KW_DMA_CH_IDLE;
        CHECK(CTLR->pass == 0u);
        CHECK(refused(direct(DMA, COPY, &x), KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)DMA, COPY));
    }
    memset(&between, 0, sizeof between);
    between.ask = 1;
    CHECK(kw_dma_start(&dev, COPY, &x) == KW_OK && between.results[2] == KW_OK);                /* the one that is meant still runs */
    CHECK(between.results[0] == KW_EGUARD && between.results[1] == KW_EGUARD && trip().trips == 2u && trip().site == KW_GUARD_SITE_DMA_PASS);
    dma_bench_run();
    CHECK(ended.calls == 1u && ended.status == KW_OK && arrived(16u) && quiet());
    forget();
    finish();
}

/* ---- a transfer that software continues -------------------------------------------------------------------- */
#if CLOSED_ON == 250
/* The next command goes on from the address registers for as long as a word in RAM says. */
static void test_again(void)
{
    static uint8_t big_from[0x21000] __attribute__((aligned(4096))), big_to[0x21000] __attribute__((aligned(4096)));
    struct dma250_data *d = DMA->data;
    const uintptr_t ch = KW_DT_DMA0_REG_BASE + 0x1000u + 0x100u * COPY;
    uint32_t k, src = 0u, dst = 0u;

    for (k = 0; k < 4u; k++) {
        struct kw_dma_xfer x;
        int good = k == 0u;

        fresh();
        CHECK(kw_dma_map(big_from, sizeof big_from, KW_DMA_TO_DEVICE, &src) == KW_OK && kw_dma_map(big_to, sizeof big_to, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
        x = (struct kw_dma_xfer){ .src = src, .dst = dst, .len = 0x10000u, .width = 1u, .dir = KW_DMA_MEM_TO_MEM };
        CHECK(kw_dma_start(DMA, COPY, &x) == KW_OK && d->left[COPY] == 0x10000u - 65280u);
        dma_bench_hold(1);
        dma_bench_run();                                        /* the first command has ended, its interrupt waits */
        CHECK(ended.calls == 0u && dma_bench_written() == 65280u);
        if (k == 1u) {                                          /* the address lies in front of a block, and the length grows into it */
            kw_reg_write32(ch + 0x18u, 0x5000u - 0x100u);
            d->left[COPY] = 0x101u;
        } else if (k == 2u) {
            kw_reg_write32(ch + 0x18u, 0xA008u);
        } else if (k == 3u) {
            kw_reg_write32(ch + 0x10u, 0x8020u);                /* the other side */
        }
        dma_bench_hold(0);
        dma_bench_run();
        CHECK(quiet() && ended.calls == 1u && ended.status == (good ? KW_OK : KW_EIO) && d->ctlr.ch[COPY].state == KW_DMA_CH_IDLE);
        CHECK(good ? trip().trips == 0u : trip().trips == 1u && trip().site == KW_GUARD_SITE_DMA);
        CHECK(k != 1u || (trip().start == 0x5000u - 0x100u && trip().count == 0x101u));
        kw_dma_unmap(big_from, sizeof big_from, KW_DMA_TO_DEVICE, src);
        kw_dma_unmap(big_to, sizeof big_to, KW_DMA_FROM_DEVICE, dst);
        kw_sim_violations = 0u;
        forget();
        finish();
    }
}
#elif CLOSED_ON == 330
/* A ring runs its program again, and the addresses are operands in RAM: 8 for the source, 14 for the destination. */
static void operand(uint32_t chan, uint32_t at, uint32_t v)
{
    uint32_t i;

    for (i = 0; i < 4u; i++)
        ((struct pl330_data *)DMA->data)->prog[chan][at + i] = (uint8_t)(v >> (8u * i));
}
static void test_again(void)
{
    uint32_t k;

    for (k = 0; k < 5u; k++) {
        const uint32_t chan = k < 2u ? PERIPH : COPY;
        const int good = k == 0u || k == 2u;
        struct kw_dma_xfer x;

        fresh();
        x = chan == COPY ? copy(from_bus, to_bus, 16u) : periph(0x3000u, 1u, 1u);
        x.flags = KW_DMA_F_CYCLIC;
        CHECK(kw_dma_start(DMA, chan, &x) == KW_OK);
        dma_bench_hold(1);
        dma_bench_run();                                        /* the first round has ended, its event waits */
        CHECK(ended.calls == 0u);
        if (k == 1u)
            operand(chan, 14u, 0x5000u + 0x2Cu);                /* the command register of the host in the place of the peripheral */
        else if (k == 3u)
            operand(chan, 14u, 0x8010u);
        else if (k == 4u)
            operand(chan, 8u, 0xA008u);
        dma_bench_step(8u);
        dma_bench_hold(0);
        dma_bench_step(8u);
        CHECK(quiet());
        if (good) {
            CHECK(ended.calls >= 1u && ended.status == KW_OK && trip().trips == 0u && kw_dma_stop(DMA, chan, NULL) == KW_OK);
        } else {
            CHECK(ended.calls == 2u && ended.status == KW_EIO && trip().trips == 1u && trip().site == KW_GUARD_SITE_DMA);
            CHECK(kw_dma_status(DMA, chan, NULL) == KW_EIO);
            (void)kw_dma_stop(DMA, chan, NULL);
        }
        dma_bench_run();
        forget();
        finish();
    }
}
#elif CLOSED_ON == 80
/* THE LIMIT. The controller fetches the items of a chain itself, and no software stands in between: whoever changes one while the chain
 * runs sends it to any address. doc/drivers/mmc.md says so. When this test fails somebody has found a way: change the text, too. */
static void test_again(void)
{
    static uint8_t big_from[0x3000] __attribute__((aligned(4096))), big_to[0x3000] __attribute__((aligned(4096)));
    struct pl080_data *d = DMA->data;
    uint32_t src = 0u, dst = 0u, i, before;
    struct kw_dma_xfer x;

    fresh();
    before = dma_bench_trespasses();
    CHECK(kw_dma_map(big_from, sizeof big_from, KW_DMA_TO_DEVICE, &src) == KW_OK && kw_dma_map(big_to, sizeof big_to, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
    x = (struct kw_dma_xfer){ .src = src, .dst = dst, .len = 0x1800u, .width = 1u, .dir = KW_DMA_MEM_TO_MEM };
    dma_bench_step(0u);
    CHECK(kw_dma_start(DMA, COPY, &x) == KW_OK);
    dma_bench_step(16u);                                        /* in the middle of the first block */
    for (i = 0; i < KW_CFG_PL080_LLI && (d->lli_used[COPY] >> i & 1u) == 0u; i++)
        ;
    CHECK(i < KW_CFG_PL080_LLI && trip().trips == 0u);
    kw_dma_sync_for_cpu(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
    d->lli[4u * i + 1u] = 0x5010u;
    kw_dma_sync_for_device(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
    dma_bench_run();
    CHECK(dma_bench_trespasses() != before && trip().trips == 0u);
    (void)kw_dma_stop(DMA, COPY, NULL);
    kw_dma_unmap(big_from, sizeof big_from, KW_DMA_TO_DEVICE, src);
    kw_dma_unmap(big_to, sizeof big_to, KW_DMA_FROM_DEVICE, dst);
    dma_bench_run();
    dma_bench_reset(0u);                                        /* the judge forgets, too */
    (void)quiet();
    kw_sim_violations = 0u;
    fresh();
    finish();
}
#else
static void test_again(void) { }                                /* this controller goes on by itself */
#endif

/* ---- the life cycle ---------------------------------------------------------------------------------------- */
enum { PROBE, RESUME, SUSPEND, REMOVE, CALLS };
static int life(const struct kw_device *dev, uint32_t what)
{
    switch (what) {
    case PROBE:   return DMA->drv->probe(dev);
    case RESUME:  return DMA->drv->resume(dev);
    case SUSPEND: return DMA->drv->suspend(dev);
    default:      DMA->drv->remove(dev); return KW_EGUARD;
    }
}
static void test_life(void)
{
    static const uint8_t states[] = { KW_DEV_READY, KW_DEV_SUSPENDED, KW_DEV_FAILED, KW_DEV_STOPPING, KW_DEV_STARTING };
    struct kw_devstate own = *DMA->state;
    struct kw_device twin = *DMA;
    struct kw_dma_xfer x;
    uint32_t what, s, copied;

    for (what = 0; what < CALLS; what++)
        for (copied = 0; copied < 2u; copied++)
            for (s = 0; s < sizeof states; s++) {
                const struct kw_device *dev = copied ? &twin : DMA;
                const uint32_t count = what <= RESUME ? 0x102u : 0x103u;
                int r;

                if (!copied && (states[s] == KW_DEV_STARTING || (what >= SUSPEND && states[s] == KW_DEV_STOPPING)))
                    continue;                                   /* that is the driver core itself */
                fresh();
                x = copy(from_bus, to_bus, sizeof from);
                dma_bench_step(0u);
                CHECK(kw_dma_start(DMA, COPY, &x) == KW_OK);
                dma_bench_step(8u);                             /* a transfer that somebody waits for */
                forget();
                own = *DMA->state;
                twin.state = &own;
                dev->state->state = states[s];
                r = life(dev, what);
                CHECK(r == KW_EGUARD && trip().trips == 1u && trip().site == KW_GUARD_SITE_DMA_PASS && trip().count == count &&
                      trip().start == (uint32_t)(uintptr_t)dev && dma_bench_accesses() == 0u);
                kw_sweep_harm += dma_bench_accesses() != 0u;    /* without the check the channels are halted */
                DMA->state->state = KW_DEV_READY;
                forget();
                dma_bench_run();
                CHECK(ended.calls == 1u && ended.status == KW_OK && arrived(sizeof from));
                if (KW_SWEEP_MUTANT == 2)
                    return;                                     /* the world is not what it was */
                finish();
            }
    fresh();                                                    /* the driver core does all four */
    CHECK(kw_dma_release(DMA, COPY) == KW_OK && kw_dma_release(DMA, PERIPH) == KW_OK);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && kw_dev_is_ready(DMA) && trip().trips == 0u);
    CHECK(kw_dma_request(DMA, COPY, 0u, done, NULL) == KW_OK && kw_dma_request(DMA, PERIPH, 0u, done, NULL) == KW_OK);
    finish();
}

int main(void)
{
    if (KW_SWEEP_MUTANT != 2 || (KW_GUARD_MUT & KW_GUARD_BIT(DMA_LIFE)) == 0u) {
        test_entry();
        test_direct();
        test_slot();
        if (KW_SWEEP_MUTANT == 0)
            test_changing();
        test_twin();
        test_pass();
        if (KW_SWEEP_MUTANT == 0)
            test_again();
    }
    if (KW_SWEEP_MUTANT == 0 || (KW_GUARD_MUT & KW_GUARD_BIT(DMA_LIFE)) != 0u)
        test_life();
    kw_sweep_verdict();
    printf("1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
