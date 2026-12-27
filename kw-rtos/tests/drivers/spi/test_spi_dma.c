/* Host test: the model controllers xspi and xqspi with each of the three DMA controllers and without one, on the kernel
 * stand-in. Every transfer runs twice, with DMA and without: the data and everything that was on the wire have to be the same.
 * Then every place at which DMA can fail. spi.cmake builds it once for each combination.
 * 커널 대역에서 xspi와 xqspi 모델 컨트롤러를 세 종류의 DMA 컨트롤러 각각과 조합하거나 DMA 없이 호스트로 테스트한다. 모든
 * 전송을 DMA 사용 여부에 따라 두 번씩 실행한다. 데이터와 신호선에 나타난 모든 값이 같아야 한다. 이어서 DMA가 실패할 수 있는
 * 모든 지점을 검사한다. spi.cmake에서 조합마다 한 번씩 빌드한다. */
#include <stdio.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drivers/dma.h>
#include <kw/drivers/spi.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "spi/xspi.h"
#include "spi_world.h"
#if SPI_WORLD_Q
#include "spi/xqspi.h"
#endif

#define Q       SPI_WORLD_IS_Q(0)                   /* spi0 is the controller that runs memory commands only
                                                     * spi0은 메모리 명령만 실행하는 컨트롤러다. */
#if KW_DT_CLASS_DMA > 0
#define DMA_ON  1
#define starts  spi_world_starts                    /* channels of the DMA controller switched on / 켜진 DMA 컨트롤러 채널 */
#define DM      spi_world_dma(0)
#else
#define DMA_ON  0
static uint32_t starts;
static struct { uint32_t min, burst; } no_dma, *const DM = &no_dma;
#endif

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 40) \
        printf("FAIL %s:%d %s   [%s]\n", __FILE__, __LINE__, #c, kw_sim_last_violation()); } } while (0)

/* ---- the device behind the chip select ------------------------------------------------------------------
 * 칩 선택 라인에 연결된 장치 */
/* Sends a pattern that depends on the number of the byte in the cycle, and keeps what it gets.
 * 주기 내 바이트 순서에 따른 패턴을 보내고 받은 값을 저장한다. */
#define LONGEST 70100u
struct talker {
    struct spi_slave pins;
    uint32_t bits;                                  /* clocks x lines since the select / 칩 선택 이후 클록 수 × 라인 수 */
    uint32_t n, hdr, from;                          /* clocks since the select; the first `hdr` of them, on one line whether or not
                                                     * somebody drives it, are the header of a command, and what follows is byte `from`
                                                     * 칩 선택 이후의 클록 수다. 처음 hdr개 클록은 구동 여부와 관계없이 라인
                                                     * 하나를 쓰는 명령 헤더이며 이어서 from번째 바이트가 온다. */
    uint32_t lines_in;                              /* lines on which it answers when nobody drives them
                                                     * 아무도 구동하지 않을 때 응답에 쓰는 라인 */
    uint8_t in[LONGEST];
};
static struct talker dev0, dev1;

static uint8_t say(uint32_t n) { return (uint8_t)(n * 7u + (n >> 8) * 13u + 3u); }
static void talker_select(struct spi_slave *s, int on, uint32_t mode, uint32_t hz)
{
    (void)mode; (void)hz;
    if (on)
        ((struct talker *)s)->bits = ((struct talker *)s)->n = 0u;
}
static uint32_t talker_clock(struct spi_slave *s, uint32_t out, uint32_t driven)
{
    struct talker *t = (struct talker *)s;
    uint32_t lines = t->n < t->hdr ? 1u : driven == 0u ? t->lines_in : driven == 1u ? 1u : driven == 3u ? 2u : 4u;
    uint32_t n, at, lv = (out & driven) | (~driven & 15u);

    if (t->hdr != 0u && t->n == t->hdr)
        t->bits = 8u * t->from;
    t->n++;
    n = t->bits / 8u;
    at = 8u - lines - t->bits % 8u;
    if (n >= LONGEST)
        return lv;
    t->bits += lines;
    if (driven != 0u)
        t->in[n] = (uint8_t)((t->in[n] & ~(((1u << lines) - 1u) << at)) | (out & ((1u << lines) - 1u)) << at);
    if (driven == 1u)
        return (lv & ~2u) | (uint32_t)(say(n) >> at & 1) << 1;
    return driven == 0u ? (uint32_t)say(n) >> at & ((1u << lines) - 1u) : lv;
}

/* ---- the world --------------------------------------------------------------------------------------------
 * 테스트 환경 */
#define SPI    (&kw_dev_spi0)
#define DMA    (&kw_dev_dma0)
#define RXDIS  (SPI_WORLD_DEPTH == 16u)
#define BUS    ((struct kw_spi_bus *)SPI->data)
static const struct kw_spi_config fast = { 50000000u, KW_SPI_MODE_0, 8u, 0u, 0u }, slow = { 1000000u, KW_SPI_MODE_0, 8u, 0u, 0u },
                                  other = { 2000000u, KW_SPI_MODE_3, 8u, 1u, 0u };
static uint32_t live0;                              /* mappings of the DMA controller for itself
                                                     * DMA 컨트롤러 자체에서 쓰는 매핑 */
#if DMA_ON
static uint32_t refs0;                              /* channels that the controllers of spi.overlay.dts have claimed
                                                     * spi.overlay.dts의 컨트롤러가 확보한 채널 */
#endif
static uint32_t pause_seed;                         /* != 0: the CPU is held up between two accesses, by up to 40 us
                                                     * != 0이면 두 접근 사이에서 CPU가 최대 40 us 지연된다. */

static uint32_t is_on(void)
{
#if SPI_WORLD_Q & 1
    return ((struct xqspi_data *)SPI->data)->on;
#else
    return ((struct xspi_data *)SPI->data)->on;
#endif
}
static uint32_t byte_us(void)
{
#if SPI_WORLD_Q & 1
    return ((struct xqspi_data *)SPI->data)->byte_us;
#else
    return ((struct xspi_data *)SPI->data)->byte_us;
#endif
}
static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    static int inside;

    (void)arg; (void)width; (void)addr; (void)value; (void)is_write;
    if (pause_seed != 0u && !inside) {
        inside = 1;
        pause_seed = pause_seed * 1664525u + 1013904223u;
        kw_sim_time_advance((pause_seed >> 16 & 3u) != 0u ? 0u : pause_seed >> 20 & 31u);
        inside = 0;
    }
}

static void world(void)
{
    const struct kw_device *const buses[4] = { &kw_dev_spi0, &kw_dev_spi1, &kw_dev_spi2, &kw_dev_spi3 };
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    dev0.pins = dev1.pins = (struct spi_slave){ talker_select, talker_clock };
    dev0.lines_in = dev1.lines_in = SPI_WORLD_LINES;
    dev0.hdr = dev1.hdr = 0u;
    spi_world_attach(0, 0, &dev0.pins);
    spi_world_attach(0, 1, &dev1.pins);
    spi_world_attach(1, 0, &dev1.pins);
    for (i = 0; i < 4u; i++) {
        memset(buses[i]->state, 0, sizeof *buses[i]->state);
        spi_world_forget(i);
    }
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(SPI));
#if DMA_ON
    CHECK(DM->min == 128u && DM->burst == spi_world_burst(SPI_WORLD_DEPTH));
    refs0 = DMA->state->refs;
#endif
    live0 = kw_sim_dma_live();
    starts = pause_seed = 0u;
    kw_sim_watch(watch, NULL);
}
static int idle(void)                               /* both channels of spi0 have ended / spi0의 두 채널이 모두 끝났다. */
{
#if DMA_ON
    uint32_t left;

    return kw_dma_status(DMA, 0u, &left) != KW_DMA_BUSY && kw_dma_status(DMA, 1u, &left) != KW_DMA_BUSY;
#else
    return 1;
#endif
}
#define CLEAN() CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == live0 && idle() && BUS->lock.nest == 0u && spi_q[0].errors == 0u)

/* ---- one call, with and without DMA ------------------------------------------------------------------------
 * 같은 호출을 DMA를 쓸 때와 쓰지 않을 때 비교 */
static uint8_t out[LONGEST + 64u] __attribute__((aligned(32))), in[LONGEST + 64u] __attribute__((aligned(32)));

enum form { TX_ONLY, RX_ONLY, TX_RX, IN_PLACE, NOTHING, MEM_READ, MEM_READ_1, MEM_WRITE, MEM_WRITE_1, FORMS };
/* One read and one write that every controller has, and the bytes of their headers.
 * 모든 컨트롤러가 지원하는 읽기 하나와 쓰기 하나, 그리고 각 헤더의 바이트 */
#define FIRST   (Q ? MEM_READ : TX_ONLY)
#define READ    (Q ? MEM_READ : RX_ONLY)
#define WRITE   (Q ? MEM_WRITE : TX_ONLY)
#define IN_READ (Q ? 5u : 0u)
#define IN_WRITE (Q ? 4u : 0u)
static uint32_t header(enum form f) { return f == MEM_READ || f == MEM_READ_1 ? 5u : f >= MEM_WRITE ? 4u : 0u; }

static int call(enum form f, const struct kw_spi_config *cfg, uint32_t len, uint32_t offset)
{
    uint32_t fl = SPI_WORLD_LINES == 4u ? KW_SPI_MEM_DATA_4 : 0u;
    struct kw_spi_buf b = { NULL, NULL, len };
    struct kw_spi_mem_op op = { .addr_len = 3u, .addr = 0x123457u, .len = len };

    dev0.from = dev1.from = header(f);
    dev0.hdr = dev1.hdr = 8u * header(f);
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
        op.data = in + offset;
        return kw_spi_mem(SPI, cfg, &op);
    default:
        op.opcode = 0x32;
        op.flags = (uint8_t)(KW_SPI_MEM_OUT | (f == MEM_WRITE ? fl : 0u));
        op.data = out + offset;
        return kw_spi_mem(SPI, cfg, &op);
    }
    return kw_spi_transfer(SPI, cfg, &b, 1u);
}

/* The channels that a call has to start: pieces of at most 4095 bytes, whole bursts and whole units of KW_DMA_ALIGN.
 * 호출이 시작해야 하는 채널이다. 최대 4095바이트씩 나누고 각 조각을 버스트 크기와 KW_DMA_ALIGN의 정수배로 맞춘다. */
static uint32_t expected(enum form f, uint32_t len, uint32_t offset)
{
#if DMA_ON
    uint32_t step = DM->burst > KW_DMA_ALIGN ? DM->burst : KW_DMA_ALIGN, n = 0u;
    int one = (f == TX_ONLY || f == NOTHING || f == MEM_WRITE_1) && RXDIS;      /* nothing is received / 수신한 것이 없다. */

    if (f == MEM_WRITE)
        one = RXDIS || SPI_WORLD_LINES == 4u;
    if (Q)
        one = 1;                                                            /* one FIFO, one channel / FIFO 하나에 채널 하나 */
    if ((offset % KW_DMA_ALIGN != 0u && f != NOTHING) || f == IN_PLACE || (f == NOTHING && !one))
        return 0u;
    for (; len >= 128u; len -= (len < 4095u ? len : 4095u) / step * step)
        n += one ? 1u : 2u;
    return n;
#else
    (void)f; (void)len; (void)offset;
    return 0u;
#endif
}

static int is_received(uint32_t from, uint32_t offset, uint32_t len)        /* in[offset ..] = what the device said from its byte `from` on
     * in[offset ..] = 장치가 from번째 바이트부터 보낸 값 */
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
    uint32_t hdr = header(f), trace[2], isr, min = DM->min, i;
    uint64_t clocks[2];
    int sends = f != RX_ONLY && f != NOTHING && f != MEM_READ && f != MEM_READ_1, r;

    for (i = 0; i < 2u; i++) {
        memset(in, 0xA5, len + offset + 1u);
        if (f == IN_PLACE)
            memcpy(in + offset, out + offset, len);
        spi_hw0.trace = 0u;
        spi_hw0.clocks = 0u;
        starts = 0u;
        isr = kw_stub_isr_count();
        DM->min = i == 0u ? min : UINT32_MAX;
        r = call(f, cfg, len, offset);
        if (i == 0u)
            min = DM->min;                          /* a driver that has given DMA up has no channel to go back to
                                                     * DMA를 포기한 드라이버에는 다시 사용할 채널이 없다. */
        CHECK(r == KW_OK && starts == (i == 0u ? expected(f, len, offset) : 0u));
        CHECK((kw_stub_isr_count() != isr) == (starts != 0u));              /* the thread slept until the handler came
             * 핸들러가 호출될 때까지 스레드가 잠들어 있었다. */
        trace[i] = spi_hw0.trace;
        clocks[i] = spi_hw0.clocks;
        if (f == RX_ONLY || f == TX_RX || f == IN_PLACE || f == MEM_READ || f == MEM_READ_1)
            CHECK(is_received(hdr, offset, len));
        CHECK(!sends || memcmp(t->in + hdr, out + offset, len) == 0);
    }
    DM->min = min;
    CHECK(trace[0] == trace[1] && clocks[0] == clocks[1] && spi_hw[0].overruns == 0u);
}

/* ---- data ------------------------------------------------------------------------------------------------------
 * 데이터 */
static void test_data(void)
{
    static const uint32_t lens[] = { 1, 7, 15, 16, 17, 127, 128, 129, 131, 132, 255, 256, 257, 4087, 4088, 4095, 4096, 4099, 8200 };
    uint32_t f, i, off;

    world();
    for (f = FIRST; f < FORMS; f++) {
        for (i = 0; i < sizeof lens / sizeof lens[0]; i++)
            for (off = 0; off < 4u; off++)
                both((enum form)f, &fast, lens[i], off);
        both((enum form)f, &slow, 300u, 0u);
        both((enum form)f, &other, 256u, 0u);                               /* another device, mode and rate on the same bus
             * 같은 버스에서 다른 장치와 모드, 전송 속도를 쓴다. */
        both((enum form)f, &slow, 128u, 4u);
        CLEAN();
    }
    both(MEM_READ, &fast, 70000u, 0u);
    both(MEM_WRITE, &fast, 70000u, 0u);
    if (!Q)
        both(TX_RX, &fast, 70000u, 0u);
    CHECK(!DMA_ON || (expected(MEM_READ, 4096u, 0u) == (Q ? 1u : 2u) && expected(MEM_READ, 70000u, 0u) == (Q ? 18u : 36u)));
    CLEAN();
    /* A CPU that is held up at any place, for longer than the FIFOs last.
     * 임의의 위치에서 CPU를 FIFO가 버틸 수 있는 시간보다 오래 지연시킨다. */
    for (f = FIRST; f < FORMS; f++) {
        for (i = 1u; i < 12u; i++) {
            pause_seed = 77u * i;
            both((enum form)f, i % 2u ? &slow : &other, 1u + 37u * i, i % 3u);
            pause_seed = 0u;
        }
    }
    CHECK(spi_hw[0].overruns == 0u);
    CLEAN();
}

/* Several buffers of one cycle, each by its own way.
 * 한 주기의 여러 버퍼를 각각 다른 방법으로 처리한다. */
static void test_buffers(void)
{
    struct kw_spi_buf b[4] = { { out, NULL, 5u }, { NULL, in, 512u }, { out + 1, NULL, 300u }, { out, in + 512, 256u } };

    world();
    memset(in, 0xA5, 1024u);
    starts = 0u;
    if (Q) {
        CHECK(kw_spi_transfer(SPI, &fast, b, 4u) == KW_ENOTSUP && spi_hw0.selects == 0u && spi_hw0.setups == 0u);
        return;
    }
    CHECK(kw_spi_transfer(SPI, &fast, b, 4u) == KW_OK && starts == (DMA_ON ? 4u : 0u) && is_received(5u, 0u, 511u) == 0);
    CHECK(in[0] == say(5u) && in[511] == say(516u) && in[512] == say(817u) && in[767] == say(1072u) && in[768] == 0xA5u);
    CHECK(memcmp(dev0.in, out, 5) == 0 && memcmp(dev0.in + 517, out + 1, 300) == 0 && memcmp(dev0.in + 817, out, 256) == 0);
    CHECK(spi_hw0.selects == 1u);
    CLEAN();
}

/* Where a thread cannot sleep, and in a header.
 * 스레드가 잠들 수 없는 곳과 헤더에서 검사한다. */
static void test_context(void)
{
    uint32_t key;

    world();
    key = kw_irq_lock();
    CHECK(call(READ, &fast, 4096u, 0u) == KW_OK && starts == 0u);
    kw_irq_unlock(key);
    kw_sim_bus_reset();
    kw_stub_reset();                                                        /* before the scheduler / 스케줄러 시작 전 */
    spi_world_map(&kw_sim_host_env);
    spi_world_attach(0, 0, &dev0.pins);
    memset(SPI->state, 0, sizeof *SPI->state);
    memset(kw_dev_spi1.state, 0, sizeof *SPI->state);
    memset(kw_dev_spi3.state, 0, sizeof *SPI->state);
    memset(kw_dev_spi2.state, 0, sizeof *SPI->state);
    spi_world_forget(0);
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0);
    memset(in, 0xA5, 4100u);
    kw_sim_watch(watch, NULL);
    starts = 0u;
    live0 = kw_sim_dma_live();
    CHECK(call(READ, &fast, 4096u, 0u) == KW_OK && starts == 0u && is_received(IN_READ, 0u, 4096u));
    CLEAN();
}

/* The time limits follow the rate: a slow bus is not a dead one.
 * 제한 시간은 전송 속도에 맞춘다. 버스가 느리다고 해서 멈춘 것은 아니다. */
static void test_slow(void)
{
    static const uint32_t hz[4] = { 4000u, 25000u, 100000u, 400000u };
    struct kw_spi_config cfg = slow;
    struct kw_spi_mem_op op = { .opcode = 0x5A, .addr_len = 4u, .dummy = Q ? 31u : 64u, .addr = 0x01020304u, .data = in, .len = 3u };
    uint32_t i;

    world();
    for (i = 0; i < 4u; i++) {
        cfg.hz = hz[i];
        dev0.hdr = 40u + op.dummy;                                          /* the longest header / 가장 긴 헤더 */
        dev0.from = 13u;
        CHECK(kw_spi_mem(SPI, &cfg, &op) == KW_OK && in[0] == say(13u) && byte_us() == 100u + 16000000u / hz[i]);
        both(MEM_READ_1, &cfg, 260u, 0u);
        both(Q ? MEM_WRITE_1 : TX_ONLY, &cfg, 256u, 0u);
    }
    CLEAN();
}

/* ---- faults -------------------------------------------------------------------------------------------------------
 * 결함 */
#if DMA_ON
#define CHANNELS (Q ? 1u : 2u)                      /* of spi0, from channel 0 on / spi0의 채널 0부터 */
static uint32_t state_of(uint32_t chan) { return ((const struct kw_dma_ctlr *)DMA->data)->ch[chan].state; }

/* After a failure: the chip select is released, the FIFOs are empty, the channels are given back, nothing is mapped, the next
 * transfers are right and use no DMA. lost: channels that did not confirm their stop.
 * 실패한 뒤에는 칩 선택이 해제되고 FIFO가 비며 채널을 반납하고 매핑이 남지 않는다. 다음 전송은 DMA 없이 올바르게 처리한다.
 * lost는 정지를 확인하지 않은 채널이다. */
static void check_given_up(uint32_t lost)
{
    uint32_t n = starts, i, still = 0u;

    for (i = 0; i < CHANNELS; i++) {
        CHECK(state_of(i) == KW_DMA_CH_FREE || state_of(i) == KW_DMA_CH_LOST);
        still += state_of(i) == KW_DMA_CH_LOST;
    }
    CHECK(still == lost && DM->dma == NULL && DMA->state->refs == refs0 - CHANNELS + lost);

    CHECK((spi_hw[0].val[0] & 0x10000u) == 0u && spi_hw[0].rx.n == 0u && spi_hw[0].tx.n == 0u && !spi_hw[0].busy);
    CHECK(spi_q[0].running == 0u && spi_q[0].n == 0u && spi_q[0].err == 0u && (!Q || (spi_q[0].val[0] & 0x20u) != 0u));
    CHECK(DM->min == UINT32_MAX && BUS->lock.nest == 0u && kw_sim_dma_live() == live0);
    memset(in, 0xA5, 4200u);
    CHECK(call(READ, &fast, 1000u, 32u) == KW_OK && is_received(IN_READ, 32u, 1000u) && starts == n);
    CHECK(call(WRITE, &fast, 1000u, 0u) == KW_OK && memcmp(dev0.in + IN_WRITE, out, 1000u) == 0 && starts == n && kw_sim_violations == 0u);
}

static void test_bus_error(void)                    /* at every unit of both channels, on every side
                                                     * 두 채널의 양쪽에서 모든 단위마다 검사한다. */
{
    static const enum form forms[4] = { READ, READ, WRITE, WRITE };
    uint32_t kind, k, total, wrong = 0u;
    int r;

    for (kind = 0; kind < SPI_DMA_ACCESSES; kind++) {
        world();
        CHECK(call(forms[kind], &fast, 256u, 0u) == KW_OK);
        total = spi_world_count[kind];              /* a DMA-330 takes whole bursts from memory at once
                                                     * DMA-330은 메모리에서 버스트 전체를 한 번에 가져온다. */
        CHECK(total == 256u || (total >= 32u && (kind == SPI_DMA_RX_MEM || kind == SPI_DMA_TX_MEM)));
        for (k = 1u; k <= total; k += k < 40u || k > 230u ? 1u : 7u) {
            world();
            spi_world_fail((enum spi_world_access)kind, k);
            r = call(forms[kind], &fast, 256u, 0u);
            wrong += r != KW_EIO;
            CHECK(r == KW_EIO && idle());
            check_given_up(0u);
        }
    }
    CHECK(wrong == 0u);
    CHECK(kw_pm_suspend() == KW_OK);                /* no channel of the failed transfer keeps the DMA controller awake
                                                     * 실패한 전송의 어떤 채널도 DMA 컨트롤러를 깨어 있게 하지 않는다. */
}

/* The data of the driver of spi0, for a driver that is gone: another one may bind to the device and use them.
 * 제거된 spi0 드라이버의 데이터다. 다른 드라이버가 장치에 바인딩해 이 데이터를 사용할 수 있다. */
#if SPI_WORLD_Q & 1
#define DATA_BYTES sizeof(struct xqspi_data)
#else
#define DATA_BYTES sizeof(struct xspi_data)
#endif
static int data_is(uint8_t byte)
{
    const uint8_t *p = SPI->data;
    uint32_t i;

    for (i = 0; i < DATA_BYTES && p[i] == byte; i++)
        ;
    return i == DATA_BYTES;
}

/* A channel that does not confirm its stop. The buffer is the caller's all the same: the request lines are off for good. And
 * nothing of the driver is left with the DMA controller.
 * 정지를 확인하지 않는 채널이다. 요청 라인은 완전히 꺼졌으므로 버퍼는 여전히 호출자 소유다. DMA 컨트롤러에는 드라이버의 정보가
 * 남지 않는다. */
static void test_no_stop(void)
{
    uint32_t i, k, untouched, lost;

    for (k = 0; k < 256u; k += 32u) {
        world();
        spi_world_no_stop();
        spi_hw0.stop_after[0] = k;                  /* the channels still run when the wait is over
                                                     * 대기가 끝나도 채널이 계속 동작한다. */
        CHECK(call(READ, &fast, 256u, 0u) == KW_EIO && state_of(0) == KW_DMA_CH_LOST);
        lost = 1u + (!Q && state_of(1) == KW_DMA_CH_LOST);      /* the transmit side may have ended by itself
                                                                 * 송신 쪽은 이미 스스로 끝났을 수도 있다. */
        CHECK(kw_sim_dma_live() == live0);
        memset(in, 0x5A, 300u);
        spi_world_repair_at = 0u;                   /* the wire goes on: what comes now is nobody's
                                                     * 신호선에는 전송이 계속된다. 이제 들어오는 데이터는 받을 곳이 없다. */
        for (i = 0; i < 50u; i++)
            kw_sim_time_advance(20u);
        for (i = untouched = 0; i < 300u; i++)
            untouched += in[i] == 0x5Au;
        CHECK(untouched == 300u && kw_sim_violations == 0u);
        check_given_up(lost);
        CHECK(kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(SPI));     /* the DMA controller has to stay awake
             * DMA 컨트롤러는 깨어 있어야 한다. */

        /* The driver goes. Whatever the hardware does with the channels then, its data are not written.
         * 드라이버가 제거된다. 이후 하드웨어가 채널을 어떻게 처리하든 드라이버 데이터에 쓰지 않는다. */
        SPI->drv->remove(SPI);
        memset(SPI->data, 0xA5, DATA_BYTES);
        CHECK(DMA->state->refs == refs0 - CHANNELS + lost);
        CHECK(DMA->drv->isr(DMA) >= 0 && data_is(0xA5));
        spi_world_forget(0);
        CHECK(SPI->drv->probe(SPI) == KW_EBUSY && is_on() == 0u && DMA->state->refs == refs0 - CHANNELS + lost);
        memset(SPI->data, 0xA5, DATA_BYTES);
        spi_world_stop_again();
        for (i = 0; i < 10u; i++)
            kw_sim_time_advance(20u);
        (void)DMA->drv->isr(DMA);
        CHECK(data_is(0xA5));
        spi_world_forget(0);
        CHECK(SPI->drv->probe(SPI) == KW_OK && DMA->state->refs == refs0 && DM->min == 128u);
        spi_hw[0].overruns = 0u;                    /* of the transfer that nobody served / 아무도 처리하지 않은 전송의 값 */
        both(READ, &fast, 256u, 0u);                /* by DMA again / 다시 DMA로 전송 */
        CLEAN();
    }
}

/* The start of the second channel is refused, and the first one, which runs already, does not confirm its stop.
 * 두 번째 채널의 시작이 거부되고 이미 실행 중인 첫 번째 채널은 정지를 확인하지 않는다. */
static void test_no_stop_at_start(void)
{
    if (Q)
        return;
    world();
    spi_world_no_stop();
    ((struct kw_dma_ctlr *)DMA->data)->ch[1].req = 200u;
    memset(in, 0xA5, 300u);
    CHECK(call(READ, &fast, 256u, 0u) == KW_OK && is_received(IN_READ, 0u, 256u));
    CHECK(state_of(0) == KW_DMA_CH_LOST && state_of(1) == KW_DMA_CH_FREE);
    check_given_up(1u);
}

/* A request line that does not rise, from the beginning (a wrong number in the devicetree) or from any unit on.
 * 요청 라인이 처음부터(devicetree에 잘못된 번호를 지정한 경우) 또는 임의의 단위부터 올라가지 않는다. */
static void test_request_lines(void)
{
    uint32_t side, k, n;
    uint64_t t0;
    int r;

    for (side = 0; side < 2u; side++) {
        for (k = 0; k <= 256u - spi_world_burst(SPI_WORLD_DEPTH); k += k < 24u ? 1u : 11u) {       /* the last burst is still to come
             * 마지막 버스트가 아직 오지 않았다. */
            for (n = 0; n < 2u; n++) {
                world();
                spi_hw0.stop_after[side] = k;
                t0 = kw_sim_time_us();
                r = call(Q ? (side == 0u ? READ : WRITE) : n == 0u ? RX_ONLY : TX_RX, &fast, 256u, 0u);
                CHECK(r == KW_ETIMEOUT && idle());
                CHECK(kw_sim_time_us() - t0 >= 1000u + 256u && kw_sim_time_us() - t0 < 1000u + 256u + 5000u);
                check_given_up(0u);
            }
        }
    }
}

/* The receive channel is served too late: SCK does not wait, a byte is lost, and the transfer says so.
 * 수신 채널을 너무 늦게 처리한다. SCK는 기다리지 않아 한 바이트를 잃고 전송 결과에 그 사실이 표시된다. */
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
            CHECK(spi_hw[0].overruns != 0u && spi_hw[0].ovr == 0u);         /* cleared behind the failure / 실패한 뒤 지운다. */
            check_given_up(0u);
        }
    }
}

static void test_refused(void)
{
    /* There are 16 places for mappings. For an xspi one is left: its receive buffer gets it, its transmit side does not.
     * 매핑 공간은 16개다. xspi가 쓸 공간이 하나만 남아 수신 버퍼는 매핑하지만 송신 쪽은 매핑하지 못한다. */
    const uint32_t taken = 16u - (Q ? 0u : 1u), channels = Q ? 1u : 2u;
    uint32_t bus[16], i, first, refs, n = 0u;

    /* No place for a mapping: the loop does it, DMA stays in use.
     * 매핑할 공간이 없어 루프가 처리한다. DMA는 계속 사용 상태다. */
    world();
    for (i = live0; i < taken; i++)
        CHECK(kw_dma_map(out + 65536u + 32u * i, 32u, KW_DMA_TO_DEVICE, &bus[i]) == KW_OK);
    memset(in, 0xA5, 300u);
    CHECK(call(READ, &fast, 256u, 0u) == KW_OK && is_received(IN_READ, 0u, 256u) && DM->min == 128u && starts <= 1u);
    for (i = live0; i < taken; i++)
        kw_dma_unmap(out + 65536u + 32u * i, 32u, KW_DMA_TO_DEVICE, bus[i]);
    both(READ, &fast, 256u, 0u);
    CLEAN();
    /* The controller refuses a start: a request line that it has not.
     * 컨트롤러에 없는 요청 라인이어서 시작을 거부한다. */
    for (first = 0; first < channels; first++) {
        world();
        ((struct kw_dma_ctlr *)DMA->data)->ch[first].req = 200u;
        memset(in, 0xA5, 300u);
        CHECK(call(READ, &fast, 256u, 0u) == KW_OK && is_received(IN_READ, 0u, 256u) && idle());
        check_given_up(0u);
    }
    /* A channel that belongs to somebody else, the first or the second: the probe fails, the owner keeps it.
     * 첫 번째 또는 두 번째 채널을 다른 사용자가 소유한 경우 probe가 실패하고 원래 소유자가 채널을 유지한다. */
    for (first = 0; first < channels; first++) {
        world();
        SPI->drv->remove(SPI);
        refs = DMA->state->refs;
        CHECK(kw_dma_request(DMA, first, 0u, NULL, NULL) == KW_OK);
        CHECK(SPI->drv->probe(SPI) == KW_EBUSY && DMA->state->refs == refs + 1u && is_on() == 0u);
        CHECK(kw_dma_request(DMA, 1u - first, 0u, NULL, NULL) == KW_OK && kw_dma_release(DMA, 1u - first) == KW_OK);
        CHECK(kw_dma_release(DMA, first) == KW_OK && SPI->drv->probe(SPI) == KW_OK && DMA->state->refs == refs + channels);
        both(READ, &fast, 256u, 0u);
        CLEAN();
        n++;
    }
    CHECK(n == channels);
}

/* The last burst becomes possible around the end of the wait, at any tick and behind any register access of the end.
 * 대기가 끝날 무렵 각 틱과 종료 처리 중의 모든 레지스터 접근 직후에 마지막 버스트가 가능해지는 경우를 검사한다. */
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
        const enum form f = !Q ? TX_RX : side == 0u ? READ : WRITE;

        for (k = 0; k < 180u; k++) {           /* a call has fewer than 80 register accesses
                                                * 호출당 레지스터 접근은 80회 미만이다. */
            world();
            spi_hw0.stop_after[side] = 256u - 8u;
            if (k < 100u) {
                spi_world_repair_at = kw_sim_time_us() + 100u * k;
            } else {
                kw_sim_at_access(k - 99u, release, NULL);
            }
            memset(in, 0xA5, 400u);
            t0 = kw_sim_time_us();
            r = call(f, &fast, 256u, 0u);
            CHECK(kw_sim_time_us() - t0 < 10000u && kw_sim_violations == 0u && kw_sim_dma_live() == live0 && idle());
            if (r == KW_OK) {
                ok++;
                CHECK((f == WRITE || is_received(header(f), 0u, 256u)) && (f == READ || memcmp(dev0.in + header(f), out, 256u) == 0) && DM->min == 128u);
            } else {
                late++;
                CHECK(r == KW_ETIMEOUT);
            }
            kw_sim_at_access(1000000u, release, NULL);
            total = starts;
            memset(in, 0xA5, 400u);
            spi_world_repair_at = 0u;
            kw_sim_time_advance(100u);                                      /* nothing is written afterwards,
                 * 이후에 아무것도 쓰지 않는다. */
            CHECK(in[0] == 0xA5u && in[255] == 0xA5u);
            CHECK(call(READ, &fast, 256u, 0u) == KW_OK && is_received(IN_READ, 0u, 256u));     /* and the next one is right
                 * 다음 전송도 올바르다. */
            CHECK((starts != total) == (r == KW_OK));
        }
    }
    printf("race: %u complete, %u late, %u at a register access\n", ok, late, release_now);
    CHECK(ok > 20u && late > 20u && release_now > 60u);
}

#endif

/* The controller dies or sticks behind any register access of a transfer, by DMA if there is one.
 * 전송 중 임의의 레지스터 접근 직후 컨트롤러가 꺼지거나 멈춘다. DMA가 있으면 DMA로 전송한다. */
static void test_dead(void)
{
    uint32_t n, how, bad = 0;
    int r;

    for (how = 0; how < 4u; how++) {
        for (n = 1; n < 80u; n++) {
            world();
            memset(in, 0xA5, 400u);
            kw_sim_at_access(n, (how & 1u) ? spi_world_freeze0 : spi_world_kill0, NULL);
            r = call((how & 2u) ? READ : MEM_WRITE, &fast, 260u, 0u);
            bad += r != KW_OK;
            CHECK((r == KW_OK || r == KW_ETIMEOUT || r == KW_EIO) && in[260] == 0xA5u);
            CHECK(BUS->lock.nest == 0u && kw_sim_dma_live() == live0 && idle() && kw_pm_suspend() == KW_OK);
        }
    }
    CHECK(bad > 20u);
}

/* ---- power, two controllers ------------------------------------------------------------------------------------------
 * 전원 관리와 컨트롤러 두 개 */
static void test_power(void)
{
    world();
    both(READ, &fast, 4096u, 0u);
    CHECK(kw_pm_suspend() == KW_OK && is_on() == 0u && call(READ, &fast, 256u, 0u) == KW_ENODEV);
#if SPI_WORLD_IS_Q(0) && DMA_ON                         /* without DMA the driver enables no cause
                                                         * DMA가 없으면 드라이버가 인터럽트 원인을 하나도 활성화하지 않는다. */
    {   /* A handler that was entered before the suspend, and that gets its lock only now: no register, and no "nobody".
         * 일시 중단 전에 진입한 핸들러가 이제야 잠금을 획득한다. 레지스터에 접근하지 않고 아무도 처리하지 않았다고 보고하지도
         * 않는다. */
        uint64_t n = kw_sim_access_count();

        CHECK(kw_dev_spi0.drv->isr(&kw_dev_spi0) == 1 && kw_sim_access_count() == n);
    }
#endif
    CHECK(kw_pm_resume() == 0 && is_on() == 1u);
    both(READ, &fast, 4096u, 0u);
    both(WRITE, &fast, 4096u, 0u);
    CLEAN();
}

#if DMA_ON
/* A fault of one controller is none of the other, which has channels of the same DMA controller.
 * 같은 DMA 컨트롤러의 채널을 쓰더라도 한 컨트롤러의 결함은 다른 컨트롤러에 영향을 주지 않는다. */
static void test_two_controllers(void)
{
    const struct kw_spi_buf b = { NULL, in, 512u };

    world();
    spi_hw0.stop_after[0] = 40u;
    CHECK(call(READ, &fast, 512u, 0u) == KW_ETIMEOUT && DM->min == UINT32_MAX && spi_world_dma(1)->min == 128u);
    dev1.hdr = 0u;
    memset(in, 0xA5, 600u);
    starts = 0u;
    CHECK(kw_spi_transfer(&kw_dev_spi1, &fast, &b, 1u) == KW_OK && starts == 2u && is_received(0u, 0u, 512u));
    check_given_up(0u);
}

#endif

#if SPI_WORLD_Q & 1
/* STATUS.ERR of the controller for memory commands: the FIFO could not serve an access, by DMA or by the CPU.
 * 메모리 명령용 컨트롤러의 STATUS.ERR는 FIFO가 DMA 또는 CPU의 접근을 처리하지 못했다는 뜻이다. */
static uint32_t hits;
static void error_now(void *arg)
{
    (void)arg;
    if (spi_q[0].running) {
        hits++;
        xqspi_model_error(&spi_q[0]);
    }
}
static void after_error(uint32_t by_dma)
{
    CHECK(spi_q[0].running == 0u && spi_q[0].n == 0u);
    CHECK(!DMA_ON || (spi_q[0].err == 0u && (spi_q[0].val[0] & 0x20u) != 0u));     /* the interrupt is ready again
         * 인터럽트가 다시 준비됐다. */
    CHECK(idle() && BUS->lock.nest == 0u && kw_sim_dma_live() == live0 && kw_sim_violations == 0u);
    CHECK(!DMA_ON || DM->min == (by_dma ? UINT32_MAX : 128u));
    memset(in, 0xA5, 1100u);                        /* nothing of the failed command reaches the next ones
                                                     * 실패한 명령은 뒤의 명령에 아무 영향도 주지 않는다. */
    CHECK(call(READ, &fast, 1000u, 0u) == KW_OK && is_received(IN_READ, 0u, 1000u));
    CHECK(call(WRITE, &fast, 1000u, 0u) == KW_OK && memcmp(dev0.in + IN_WRITE, out, 1000u) == 0 && kw_sim_violations == 0u);
}
static void test_error(void)
{
    const uint32_t len = 263u, burst = DMA_ON ? DM->burst : 1u, step = burst > 4u ? burst : 4u;
    const uint32_t by_dma = DMA_ON ? len / step * step - burst : 0u;    /* behind it: the last burst of the piece, the loop
         * 그 뒤에는 조각의 마지막 버스트와 루프가 온다. */
    uint32_t dir, k, n, was;
    uint64_t t0, dt;
    int r;

    for (dir = 0; dir < 2u; dir++) {
        for (k = 1u; k <= len; k++) {               /* at every byte / 모든 바이트에서 */
            world();
            spi_q[0].fail_at = k;
            t0 = kw_sim_time_us();
            r = call(dir == 0u ? READ : WRITE, &fast, len, 0u);
            dt = kw_sim_time_us() - t0;
            CHECK(r == KW_EIO || r == KW_ETIMEOUT);
            if (k <= by_dma)
                CHECK(r == KW_EIO && dt < 1100u);   /* the handler woke the thread at the first tick: the time limit is above
                                                     * 1250 us, and at its end the result is KW_ETIMEOUT
                                                     * 핸들러가 첫 틱에 스레드를 깨웠다. 제한 시간은 1250 us보다 길며 다 지나면
                                                     * 결과는 KW_ETIMEOUT이다. */
            after_error(k <= by_dma);
        }
        for (n = 1u; n < 60u; n++) {                /* behind every register access / 모든 레지스터 접근 직후 */
            world();
            was = hits;
            kw_sim_at_access(n, error_now, NULL);
            r = call(dir == 0u ? READ : WRITE, &fast, len, 0u);
            kw_sim_at_access(1000000u, error_now, NULL);
            CHECK(hits == was ? r == KW_OK : r == KW_EIO || r == KW_ETIMEOUT);
            after_error(DM->min == UINT32_MAX);
        }
    }
    printf("errors behind a register access: %u\n", hits);
    CHECK(hits >= 2u);
}

/* What this controller cannot do is refused before a register is touched.
 * 이 컨트롤러가 지원하지 않는 동작은 레지스터에 접근하기 전에 거부한다. */
static void test_refused_commands(void)
{
    struct kw_spi_mem_op op = { .opcode = 0x03, .addr_len = 3u, .data = in, .len = 4u };
    struct kw_spi_config cfg;
    uint32_t i, n;

    world();
    n = spi_q[0].regs.nwrite;
    for (i = 0; i < 6u; i++) {
        cfg = fast;
        cfg.mode = i == 0u ? 1u : i == 1u ? KW_SPI_CS_HIGH : i == 2u ? KW_SPI_LSB_FIRST | KW_SPI_MODE_3 : KW_SPI_MODE_0;
        cfg.bits = i == 3u ? 16u : 8u;
        cfg.cs = i == 4u ? 2u : 0u;
        op.dummy = i == 5u ? 32u : 0u;
        CHECK(kw_spi_mem(SPI, &cfg, &op) == KW_ENOTSUP);
    }
    op.dummy = 0u;
    for (i = 1u; i < 16u; i++) {                    /* lines: more than there are, or both numbers at once
                                                     * 실제보다 많은 라인 수를 지정하거나 두 값을 동시에 지정한다. */
        const uint32_t a = i & 3u, l = i >> 2, most = SPI_WORLD_LINES == 4u ? 2u : 0u;

        op.flags = (uint8_t)(i | KW_SPI_MEM_CHECK);
        CHECK(kw_spi_mem(SPI, &fast, &op) == (a <= most && l <= most ? KW_OK : KW_ENOTSUP));
    }
    op.flags = 0u;
    op.addr_len = 2u;
    CHECK(kw_spi_mem(SPI, &fast, &op) == KW_ENOTSUP && spi_q[0].regs.nwrite == n && spi_q[0].selects == 0u);
    op.addr_len = 3u;
    cfg = fast;
    cfg.hz = 100u;                                  /* slower than CLKDIV can make / CLKDIV로 만들 수 있는 속도보다 느리다. */
    CHECK(kw_spi_mem(SPI, &cfg, &op) == KW_EINVAL && spi_q[0].selects == 0u);
    CHECK(kw_spi_mem(SPI, &fast, &op) == KW_OK);
    CLEAN();
}
#endif

int main(void)
{
    uint32_t i;

    for (i = 0; i < sizeof out; i++)
        out[i] = (uint8_t)(i * 5u + (i >> 8) + 1u);
    test_data();
    test_buffers();
    test_context();
    test_slow();
#if DMA_ON
    test_bus_error();
    test_no_stop();
    test_no_stop_at_start();
    test_request_lines();
    if (!Q)
        test_overrun();                             /* the clock of an xqspi waits / xqspi의 클록은 기다린다. */
    test_refused();
    test_race();
    test_two_controllers();
#endif
    test_dead();
    test_power();
#if SPI_WORLD_Q & 1
    test_error();
    test_refused_commands();
#endif
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
