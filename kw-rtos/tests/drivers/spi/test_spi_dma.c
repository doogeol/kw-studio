/* Host test: the model controller xspi with a PL080, on the kernel stand-in. Every transfer runs twice, with DMA and without:
 * the data and everything that was on the wire have to be the same. Then every place at which DMA can fail. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include "dma/pl080.h"
#include <kw/drivers/dma.h>
#include <kw/drivers/spi.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "spi/xspi.h"
#include "spi_world.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 40) \
        printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, kw_sim_last_violation()); } } while (0)

/* ---- the device behind the chip select ------------------------------------------------------------------ */
/* Sends a pattern that depends on the number of the byte in the cycle, and keeps what it gets. */
#define LONGEST 70100u
struct talker {
    struct spi_slave pins;
    uint32_t bits;                                  /* clocks x lines since the select */
    uint32_t lines_in;                              /* lines on which it answers when nobody drives them */
    uint8_t in[LONGEST];
};
static struct talker dev0, dev1;

static uint8_t say(uint32_t n) { return (uint8_t)(n * 7u + (n >> 8) * 13u + 3u); }
static void talker_select(struct spi_slave *s, int on, uint32_t mode, uint32_t hz)
{
    (void)mode; (void)hz;
    if (on)
        ((struct talker *)s)->bits = 0u;
}
static uint32_t talker_clock(struct spi_slave *s, uint32_t out, uint32_t driven)
{
    struct talker *t = (struct talker *)s;
    uint32_t lines = driven == 0u ? t->lines_in : driven == 1u ? 1u : driven == 3u ? 2u : 4u;
    uint32_t n = t->bits / 8u, at = 8u - lines - t->bits % 8u, lv = (out & driven) | (~driven & 15u);

    if (n >= LONGEST)
        return lv;
    t->bits += lines;
    if (driven != 0u)
        t->in[n] = (uint8_t)((t->in[n] & ~(((1u << lines) - 1u) << at)) | (out & ((1u << lines) - 1u)) << at);
    if (driven == 1u)
        return (lv & ~2u) | (uint32_t)(say(n) >> at & 1) << 1;
    return driven == 0u ? (uint32_t)say(n) >> at & ((1u << lines) - 1u) : lv;
}

/* ---- the world -------------------------------------------------------------------------------------------- */
#define SPI    (&kw_dev_spi0)
#define DMA    (&kw_dev_dma0)
#define RXDIS  (SPI_WORLD_DEPTH == 16u)
static const struct kw_spi_config fast = { 50000000u, KW_SPI_MODE_0, 8u, 0u, 0u }, slow = { 1000000u, KW_SPI_MODE_0, 8u, 0u, 0u },
                                  other = { 2000000u, KW_SPI_MODE_3, 8u, 1u, 0u };
static uint32_t starts;                             /* channels of the DMA controller switched on */
static uint32_t pause_seed;                         /* != 0: the CPU is held up between two accesses, by up to 40 us */

static struct xspi_data *data(const struct kw_device *dev) { return dev->data; }
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    static int inside;

    (void)arg; (void)width;
    if (is_write && addr >= KW_DT_DMA0_REG_BASE + 0x100u && (addr & 0x1Fu) == 0x10u && (value & 1u) != 0u)
        starts++;
    if (pause_seed != 0u && !inside) {
        inside = 1;
        pause_seed = pause_seed * 1664525u + 1013904223u;
        kw_sim_time_advance((pause_seed >> 16 & 3u) != 0u ? 0u : pause_seed >> 20 & 31u);
        inside = 0;
    }
}

static void world(void)
{
    const struct kw_device *const buses[3] = { &kw_dev_spi0, &kw_dev_spi1, &kw_dev_spi3 };
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    dev0.pins = dev1.pins = (struct spi_slave){ talker_select, talker_clock };
    dev0.lines_in = dev1.lines_in = SPI_WORLD_LINES;
    xspi_model_attach(&spi_hw[0], 0, &dev0.pins);
    xspi_model_attach(&spi_hw[0], 1, &dev1.pins);
    xspi_model_attach(&spi_hw[1], 0, &dev1.pins);
    for (i = 0; i < 3u; i++) {
        memset(buses[i]->state, 0, sizeof *buses[i]->state);
        memset(buses[i]->data, 0, sizeof(struct xspi_data));
    }
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(SPI) && data(SPI)->dma.min == 128u);
    CHECK(data(SPI)->dma.burst == (SPI_WORLD_DEPTH == 16u ? 8u : 1u));
    starts = pause_seed = 0u;
    kw_sim_watch(watch, NULL);
}
static int idle(void)                               /* both channels of spi0 have ended */
{
    uint32_t left;

    return kw_dma_status(DMA, 0u, &left) != KW_DMA_BUSY && kw_dma_status(DMA, 1u, &left) != KW_DMA_BUSY;
}
#define CLEAN() CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u && idle() && data(SPI)->bus.lock.nest == 0u)

/* ---- one call, with and without DMA ------------------------------------------------------------------------ */
static uint8_t out[LONGEST + 64u] __attribute__((aligned(32))), in[LONGEST + 64u] __attribute__((aligned(32)));

enum form { TX_ONLY, RX_ONLY, TX_RX, IN_PLACE, NOTHING, MEM_READ, MEM_READ_1, MEM_WRITE, MEM_WRITE_1, FORMS };

static int call(enum form f, const struct kw_spi_config *cfg, uint32_t len, uint32_t offset)
{
    uint32_t fl = SPI_WORLD_LINES == 4u ? KW_SPI_MEM_DATA_4 : 0u;
    struct kw_spi_buf b = { NULL, NULL, len };
    struct kw_spi_mem_op op = { .addr_len = 3u, .addr = 0x123457u, .len = len };

    switch (f) {
    case TX_ONLY:  b.tx = out + offset; break;
    case RX_ONLY:  b.rx = in + offset; break;
    case TX_RX:    b.tx = out + offset; b.rx = in + offset; break;
    case IN_PLACE: b.tx = b.rx = in + offset; break;
    case NOTHING:  break;
    case MEM_READ:
    case MEM_READ_1:
        op.opcode = 0x6B;
        op.dummy = 8u;
        op.flags = f == MEM_READ ? (uint8_t)fl : 0u;
        op.data.in = in + offset;
        return kw_spi_mem(SPI, cfg, &op);
    default:
        op.opcode = 0x32;
        op.flags = (uint8_t)(KW_SPI_MEM_OUT | (f == MEM_WRITE ? fl : 0u));
        op.data.out = out + offset;
        return kw_spi_mem(SPI, cfg, &op);
    }
    return kw_spi_transfer(SPI, cfg, &b, 1u);
}

/* The channels that a call has to start: pieces of at most 4095 bytes, whole bursts and whole units of KW_DMA_ALIGN. */
static uint32_t expected(enum form f, uint32_t len, uint32_t offset)
{
    uint32_t step = data(SPI)->dma.burst > KW_DMA_ALIGN ? data(SPI)->dma.burst : KW_DMA_ALIGN, n = 0u;
    int one = (f == TX_ONLY || f == NOTHING || f == MEM_WRITE_1) && RXDIS;      /* nothing is received */

    if (f == MEM_WRITE)
        one = RXDIS || SPI_WORLD_LINES == 4u;
    if ((offset % KW_DMA_ALIGN != 0u && f != NOTHING) || f == IN_PLACE || (f == NOTHING && !one))
        return 0u;
    for (; len >= 128u; len -= (len < 4095u ? len : 4095u) / step * step)
        n += one ? 1u : 2u;
    return n;
}

static int is_received(uint32_t from, uint32_t offset, uint32_t len)        /* in[offset ..] = what the device said from its byte `from` on */
{
    uint32_t i;

    for (i = 0; i < len; i++)
        if (in[offset + i] != say(from + i))
            return 0;
    return in[offset + len] == 0xA5u && (offset == 0u || in[offset - 1u] == 0xA5u);
}

static void both(enum form f, const struct kw_spi_config *cfg, uint32_t len, uint32_t offset)
{
    const struct talker *t = cfg->cs == 0u ? &dev0 : &dev1;
    uint32_t hdr = f == MEM_READ || f == MEM_READ_1 ? 5u : f >= MEM_WRITE ? 4u : 0u, trace[2], isr, min = data(SPI)->dma.min, i;
    uint64_t clocks[2];
    int sends = f != RX_ONLY && f != NOTHING && f != MEM_READ && f != MEM_READ_1, r;

    for (i = 0; i < 2u; i++) {
        memset(in, 0xA5, len + offset + 1u);
        if (f == IN_PLACE)
            memcpy(in + offset, out + offset, len);
        spi_hw[0].trace = 0u;
        spi_hw[0].clocks = 0u;
        starts = 0u;
        isr = kw_stub_isr_count();
        data(SPI)->dma.min = i == 0u ? min : UINT32_MAX;
        r = call(f, cfg, len, offset);
        CHECK(r == KW_OK && starts == (i == 0u ? expected(f, len, offset) : 0u));
        CHECK((kw_stub_isr_count() != isr) == (starts != 0u));              /* the thread slept until the handler came */
        trace[i] = spi_hw[0].trace;
        clocks[i] = spi_hw[0].clocks;
        if (f == RX_ONLY || f == TX_RX || f == IN_PLACE || f == MEM_READ || f == MEM_READ_1)
            CHECK(is_received(hdr, offset, len));
        CHECK(!sends || memcmp(t->in + hdr, out + offset, len) == 0);
    }
    data(SPI)->dma.min = min;
    CHECK(trace[0] == trace[1] && clocks[0] == clocks[1] && spi_hw[0].overruns == 0u);
}

/* ---- data ------------------------------------------------------------------------------------------------------ */
static void test_data(void)
{
    static const uint32_t lens[] = { 1, 7, 15, 16, 17, 127, 128, 129, 131, 132, 255, 256, 257, 4087, 4088, 4095, 4096, 4099, 8200 };
    uint32_t f, i, off;

    world();
    for (f = 0; f < FORMS; f++) {
        for (i = 0; i < sizeof lens / sizeof lens[0]; i++)
            for (off = 0; off < 4u; off++)
                both((enum form)f, &fast, lens[i], off);
        both((enum form)f, &slow, 300u, 0u);
        both((enum form)f, &other, 256u, 0u);                               /* another device, mode and rate on the same bus */
        both((enum form)f, &slow, 128u, 4u);
        CLEAN();
    }
    both(MEM_READ, &fast, 70000u, 0u);
    both(MEM_WRITE, &fast, 70000u, 0u);
    both(TX_RX, &fast, 70000u, 0u);
    CHECK(expected(MEM_READ, 4096u, 0u) == 2u && (RXDIS ? expected(MEM_READ, 70000u, 0u) == 36u : 1));
    CLEAN();
    /* A CPU that is held up at any place, for longer than the FIFOs last. */
    for (f = 0; f < FORMS; f++) {
        for (i = 1u; i < 12u; i++) {
            pause_seed = 77u * i;
            both((enum form)f, i % 2u ? &slow : &other, 1u + 37u * i, i % 3u);
            pause_seed = 0u;
        }
    }
    CHECK(spi_hw[0].overruns == 0u);
    CLEAN();
}

/* Several buffers of one cycle, each by its own way. */
static void test_buffers(void)
{
    struct kw_spi_buf b[4] = { { out, NULL, 5u }, { NULL, in, 512u }, { out + 1, NULL, 300u }, { out, in + 512, 256u } };

    world();
    memset(in, 0xA5, 1024u);
    starts = 0u;
    CHECK(kw_spi_transfer(SPI, &fast, b, 4u) == KW_OK && starts == 4u && is_received(5u, 0u, 511u) == 0);
    CHECK(in[0] == say(5u) && in[511] == say(516u) && in[512] == say(817u) && in[767] == say(1072u) && in[768] == 0xA5u);
    CHECK(memcmp(dev0.in, out, 5) == 0 && memcmp(dev0.in + 517, out + 1, 300) == 0 && memcmp(dev0.in + 817, out, 256) == 0);
    CHECK(spi_hw[0].selects == 1u);
    CLEAN();
}

/* Where a thread cannot sleep, and in a header. */
static void test_context(void)
{
    uint32_t key;

    world();
    key = kw_irq_lock();
    CHECK(call(RX_ONLY, &fast, 4096u, 0u) == KW_OK && starts == 0u);
    kw_irq_unlock(key);
    kw_sim_bus_reset();
    kw_stub_reset();                                                        /* before the scheduler */
    spi_world_map(&kw_sim_host_env);
    xspi_model_attach(&spi_hw[0], 0, &dev0.pins);
    memset(SPI->state, 0, sizeof *SPI->state);
    memset(kw_dev_spi1.state, 0, sizeof *SPI->state);
    memset(kw_dev_spi3.state, 0, sizeof *SPI->state);
    memset(SPI->data, 0, sizeof(struct xspi_data));
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0);
    memset(in, 0xA5, 4100u);
    kw_sim_watch(watch, NULL);
    starts = 0u;
    CHECK(call(RX_ONLY, &fast, 4096u, 0u) == KW_OK && starts == 0u && is_received(0u, 0u, 4096u));
    CLEAN();
}

/* The time limits follow the rate: a slow bus is not a dead one. */
static void test_slow(void)
{
    static const uint32_t hz[4] = { 4000u, 25000u, 100000u, 400000u };
    struct kw_spi_config cfg = slow;
    struct kw_spi_mem_op op = { .opcode = 0x5A, .addr_len = 4u, .dummy = 64u, .addr = 0x01020304u, .data.in = in, .len = 3u };
    uint32_t i;

    world();
    for (i = 0; i < 4u; i++) {
        cfg.hz = hz[i];
        CHECK(kw_spi_mem(SPI, &cfg, &op) == KW_OK && in[0] == say(13u) && data(SPI)->byte_us == 100u + 16000000u / hz[i]);
        both(MEM_READ_1, &cfg, 260u, 0u);
        both(TX_ONLY, &cfg, 256u, 0u);
    }
    CLEAN();
}

/* ---- faults ------------------------------------------------------------------------------------------------------- */
/* After a failure: the chip select is released, the FIFOs are empty, the next transfers are right and use no DMA. */
static void check_given_up(uint32_t live)
{
    uint32_t n = starts;

    CHECK((spi_hw[0].regs.val[0] & 0x10000u) == 0u && spi_hw[0].rx.n == 0u && spi_hw[0].tx.n == 0u && !spi_hw[0].busy);
    CHECK(data(SPI)->dma.min == UINT32_MAX && data(SPI)->bus.lock.nest == 0u && kw_sim_dma_live() == live);
    memset(in, 0xA5, 4200u);
    CHECK(call(RX_ONLY, &fast, 1000u, 32u) == KW_OK && is_received(0u, 32u, 1000u) && starts == n);
    CHECK(call(TX_ONLY, &fast, 1000u, 0u) == KW_OK && memcmp(dev0.in, out, 1000u) == 0 && starts == n && kw_sim_violations == 0u);
}

static void test_bus_error(void)                    /* at every unit of both channels, on every side */
{
    static const enum form forms[4] = { RX_ONLY, RX_ONLY, TX_ONLY, TX_ONLY };
    uint32_t kind, k, wrong = 0u;
    int r;

    for (kind = 0; kind < SPI_DMA_ACCESSES; kind++) {
        for (k = 1u; k <= 256u; k += k < 40u || k > 230u ? 1u : 7u) {
            world();
            spi_world_fail((enum spi_world_access)kind, k);
            r = call(kind == SPI_DMA_TX_MEM || kind == SPI_DMA_TX_REG ? forms[kind] : RX_ONLY, &fast, 256u, 0u);
            wrong += r != KW_EIO;
            CHECK(r == KW_EIO && idle());
            check_given_up(0u);
        }
    }
    CHECK(wrong == 0u);
}

static void test_no_stop(void)                      /* a channel that does not confirm its stop */
{
    world();
    pl080_model_set(&spi_dma_hw, PL080_KNOB_DISABLE_DELAY, ~0u);
    spi_hw[0].stop_after[0] = 96u;                  /* both channels still run when the wait is over */
    CHECK(call(RX_ONLY, &fast, 256u, 0u) == KW_EIO && !idle());
    check_given_up(spi_world_count[SPI_DMA_TX_MEM] < 256u ? 2u : 1u);
    CHECK(kw_sim_dma_live() != 0u);
}

/* A request line that does not rise, from the beginning (a wrong number in the devicetree) or from any unit on. */
static void test_request_lines(void)
{
    uint32_t side, k, n;
    uint64_t t0;
    int r;

    for (side = 0; side < 2u; side++) {
        for (k = 0; k <= 256u - (SPI_WORLD_DEPTH == 16u ? 8u : 1u); k += k < 24u ? 1u : 11u) {    /* the last burst is still to come */
            for (n = 0; n < 2u; n++) {
                world();
                spi_hw[0].stop_after[side] = k;
                t0 = kw_sim_time_us();
                r = call(n == 0u ? RX_ONLY : TX_RX, &fast, 256u, 0u);
                CHECK(r == KW_ETIMEOUT && idle());
                CHECK(kw_sim_time_us() - t0 >= 1000u + 256u && kw_sim_time_us() - t0 < 1000u + 256u + 5000u);
                check_given_up(0u);
            }
        }
    }
}

/* The receive channel is served too late: SCK does not wait, a byte is lost, and the transfer says so. */
static void test_overrun(void)
{
    uint32_t late;

    for (late = 1u; late <= 3u * SPI_WORLD_DEPTH; late++) {
        world();
        memset(in, 0xA5, 300u);
        spi_hw[0].hold[0] = late;
        if (late <= SPI_WORLD_DEPTH / 2u) {
            CHECK(call(RX_ONLY, &fast, 256u, 0u) == KW_OK && is_received(0u, 0u, 256u) && spi_hw[0].overruns == 0u);
            CLEAN();
        } else if (call(RX_ONLY, &fast, 256u, 0u) == KW_OK) {
            CHECK(spi_hw[0].overruns == 0u && is_received(0u, 0u, 256u) && late <= SPI_WORLD_DEPTH);
        } else {
            CHECK(spi_hw[0].overruns != 0u && spi_hw[0].ovr == 0u);         /* cleared behind the failure */
            check_given_up(0u);
        }
    }
}

static void test_refused(void)
{
    uint32_t bus[16], i, first, refs, n = 0u;

    /* No place for a mapping: the loop does it, DMA stays in use. */
    world();
    for (i = 0; i < 15u; i++)
        CHECK(kw_dma_map(out + 65536u + 32u * i, 32u, KW_DMA_TO_DEVICE, &bus[i]) == KW_OK);
    memset(in, 0xA5, 300u);
    CHECK(call(RX_ONLY, &fast, 256u, 0u) == KW_OK && is_received(0u, 0u, 256u) && data(SPI)->dma.min == 128u);
    for (i = 0; i < 15u; i++)
        kw_dma_unmap(out + 65536u + 32u * i, 32u, KW_DMA_TO_DEVICE, bus[i]);
    both(RX_ONLY, &fast, 256u, 0u);
    CLEAN();
    /* The controller refuses a start: a request line that it has not. */
    for (first = 0; first < 2u; first++) {
        struct pl080_data *d = DMA->data;

        world();
        d->ctlr.ch[first].req = 200u;
        memset(in, 0xA5, 300u);
        CHECK(call(RX_ONLY, &fast, 256u, 0u) == KW_OK && is_received(0u, 0u, 256u) && idle());
        check_given_up(0u);
    }
    /* A channel that belongs to somebody else, the first or the second: the probe fails, the owner keeps it. */
    for (first = 0; first < 2u; first++) {
        world();
        kw_drv_xspi.remove(SPI);
        refs = DMA->state->refs;
        CHECK(kw_dma_request(DMA, first, 0u, NULL, NULL) == KW_OK);
        CHECK(kw_drv_xspi.probe(SPI) == KW_EBUSY && DMA->state->refs == refs + 1u && data(SPI)->on == 0u);
        CHECK(kw_dma_request(DMA, 1u - first, 0u, NULL, NULL) == KW_OK && kw_dma_release(DMA, 1u - first) == KW_OK);
        CHECK(kw_dma_release(DMA, first) == KW_OK && kw_drv_xspi.probe(SPI) == KW_OK && DMA->state->refs == refs + 2u);
        both(RX_ONLY, &fast, 256u, 0u);
        CLEAN();
        n++;
    }
    CHECK(n == 2u);
}

/* The last burst becomes possible around the end of the wait, at any tick and behind any register access of the end. */
static uint32_t release_now;
static void release(void *arg)
{
    (void)arg;
    release_now++;
    spi_world_repair_at = 0u;
    kw_sim_time_advance(1u);
}
static void test_race(void)
{
    uint32_t side, k, ok = 0, late = 0, total;
    uint64_t t0;
    int r;

    for (side = 0; side < 2u; side++) {
        for (k = 0; k < 180u; k++) {           /* a call has fewer than 80 register accesses */
            world();
            spi_hw[0].stop_after[side] = 256u - 8u;
            if (k < 100u) {
                spi_world_repair_at = kw_sim_time_us() + 100u * k;
            } else {
                kw_sim_at_access(k - 99u, release, NULL);
            }
            memset(in, 0xA5, 400u);
            t0 = kw_sim_time_us();
            r = call(TX_RX, &fast, 256u, 0u);
            CHECK(kw_sim_time_us() - t0 < 10000u && kw_sim_violations == 0u && kw_sim_dma_live() == 0u && idle());
            if (r == KW_OK) {
                ok++;
                CHECK(is_received(0u, 0u, 256u) && memcmp(dev0.in, out, 256u) == 0 && data(SPI)->dma.min == 128u);
            } else {
                late++;
                CHECK(r == KW_ETIMEOUT);
            }
            kw_sim_at_access(1000000u, release, NULL);
            total = starts;
            memset(in, 0xA5, 400u);
            spi_world_repair_at = 0u;
            kw_sim_time_advance(100u);                                      /* nothing is written afterwards, */
            CHECK(in[0] == 0xA5u && in[255] == 0xA5u);
            CHECK(call(RX_ONLY, &fast, 256u, 0u) == KW_OK && is_received(0u, 0u, 256u));       /* and the next one is right */
            CHECK((starts != total) == (r == KW_OK));
        }
    }
    printf("race: %u complete, %u late, %u at a register access\n", ok, late, release_now);
    CHECK(ok > 20u && late > 20u && release_now > 60u);
}

/* The controller dies or sticks behind any register access of a transfer by DMA. */
static void kill(void *arg) { xspi_model_kill(arg); }
static void freeze(void *arg) { xspi_model_freeze(arg); }
static void test_dead(void)
{
    uint32_t n, how, bad = 0;
    int r;

    for (how = 0; how < 4u; how++) {
        for (n = 1; n < 80u; n++) {
            world();
            memset(in, 0xA5, 400u);
            kw_sim_at_access(n, (how & 1u) ? freeze : kill, &spi_hw[0]);
            r = call((how & 2u) ? RX_ONLY : MEM_WRITE, &fast, 260u, 0u);
            bad += r != KW_OK;
            CHECK((r == KW_OK || r == KW_ETIMEOUT || r == KW_EIO) && in[260] == 0xA5u);
            CHECK(data(SPI)->bus.lock.nest == 0u && kw_sim_dma_live() == 0u && idle() && kw_pm_suspend() == KW_OK);
        }
    }
    CHECK(bad > 20u);
}

/* ---- power, two controllers ------------------------------------------------------------------------------------------ */
static void test_power(void)
{
    world();
    both(RX_ONLY, &fast, 4096u, 0u);
    CHECK(kw_pm_suspend() == KW_OK && data(SPI)->on == 0u && call(RX_ONLY, &fast, 256u, 0u) == KW_ENODEV);
    CHECK(kw_pm_resume() == 0 && data(SPI)->on == 1u);
    both(RX_ONLY, &fast, 4096u, 0u);
    both(TX_ONLY, &fast, 4096u, 0u);
    CLEAN();
}

/* A fault of one controller is none of the other, which has channels of the same DMA controller. */
static void test_two_controllers(void)
{
    const struct kw_spi_buf b = { NULL, in, 512u };

    world();
    spi_hw[0].stop_after[0] = 40u;
    CHECK(call(RX_ONLY, &fast, 512u, 0u) == KW_ETIMEOUT && data(SPI)->dma.min == UINT32_MAX && data(&kw_dev_spi1)->dma.min == 128u);
    memset(in, 0xA5, 600u);
    starts = 0u;
    CHECK(kw_spi_transfer(&kw_dev_spi1, &fast, &b, 1u) == KW_OK && starts == 2u && is_received(0u, 0u, 512u));
    check_given_up(0u);
}

int main(void)
{
    uint32_t i;

    for (i = 0; i < sizeof out; i++)
        out[i] = (uint8_t)(i * 5u + (i >> 8) + 1u);
    test_data();
    test_buffers();
    test_context();
    test_slow();
    test_bus_error();
    test_no_stop();
    test_request_lines();
    test_overrun();
    test_refused();
    test_race();
    test_dead();
    test_power();
    test_two_controllers();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
