/* The cases of the DMA-330 alone: the programs, the debug interface, faults, what an earlier image leaves behind, and how much
 * is left after a stop at every single instruction. The model (tests/models/pl330_model.h) reports a program that breaks its
 * rules, so most cases need no more than the violations that finish() looks for.
 * DMA-330 전용 테스트다. 프로그램과 디버그 인터페이스, 결함, 이전 이미지가 남긴 상태, 각 명령어에서 정지한 뒤의 잔여량을
 * 검사한다. 모델(tests/models/pl330_model.h)이 규칙을 위반한 프로그램을 보고하므로 대부분은 finish()에서 위반 여부만 확인하면
 * 된다. */
#include <string.h>
#include "bench_pl330.h"
#include "dma/pl330.h"
#include "dma_suite.h"
#include <kw/dtcfg/pl330.h>

#define M       (&bench_pl330)
#define RX_CHAN 1u                              /* channel 1 receives from dmadev0, / 채널 1은 dmadev0에서 받는다. */
#define TX_CHAN 2u                              /* channel 2 sends to it, / 채널 2는 그 장치로 보낸다. */
#define COPY    0u                              /* and channel 0 copies / 채널 0은 복사한다. */

static struct pl330_data *data(void) { return DMA->data; }
static const uint8_t *prog(uint32_t chan) { return data()->prog[chan]; }

static void take_all(void)
{
    claim(COPY, 0u);
    claim(RX_CHAN, dma_bench_caps.dev_req);
    claim(TX_CHAN, dma_bench_caps.dev_tx_req);
}
static uint32_t chan_of(uint32_t dir) { return dir == KW_DMA_MEM_TO_MEM ? COPY : dir == KW_DMA_MEM_TO_DEV ? TX_CHAN : RX_CHAN; }

/* A build of the hardware of our own, all three channels claimed.
 * 하드웨어를 직접 구성하고 채널 세 개를 모두 확보한다. */
static void custom(struct bench_pl330_build build)
{
    bench_pl330_custom = build;
    fresh(BENCH_PL330_CUSTOM, 0u);
}
static const struct bench_pl330_build common = { 8u, 32u, 8u, 0u, 256u, 4u, 3u };

/* The same without a look at the result of the probe, which it returns.
 * 같은 작업을 하되 probe 결과를 검사하지 않고 그대로 반환한다. */
static int probe(struct bench_pl330_build build)
{
    bench_pl330_custom = build;
    dma_bench_reset(BENCH_PL330_CUSTOM);
    kw_stub_reset();
    kw_stub_start();
    return kw_dev_error(DMA);
}
static void probe_failed(int error)
{
    CHECK(kw_dev_state(DMA) == KW_DEV_FAILED && kw_dev_error(DMA) == error);
    CHECK(kw_sim_dma_live() == 0u && BENCH_PL330_CLOCKS == 0 && data()->prog_bus == 0u && kw_sim_violations == 0u);
}

/* The controller with other quirks than the node in the devicetree has. For kw_dma_start(): the handler keeps the node.
 * devicetree 노드와 특성이 다른 컨트롤러다. kw_dma_start()에 사용하며 핸들러는 기존 노드를 유지한다. */
static struct kw_device variant;
const struct kw_device *const kw_test_extra_device = &variant;

static const struct kw_device *with_flags(uint32_t flags)
{
    static struct pl330_cfg cfg;

    cfg = *(const struct pl330_cfg *)DMA->cfg;
    cfg.flags = (uint8_t)flags;
    variant = *DMA;
    variant.cfg = &cfg;
    return &variant;
}

/* ---- the programs, byte by byte -----------------------------------------------------------------------------------
 * 프로그램을 바이트 단위로 검사 */
static void golden(uint32_t ns, uint32_t flags, uint32_t chan, uint32_t req, const struct kw_dma_xfer *x, const char *hex)
{
    struct bench_pl330_build build = common;
    uint32_t n, left = 0u;
    uint8_t want[PL330_PROG_BYTES];

    for (n = 0u; hex[2u * n] != '\0'; n++)
        want[n] = (uint8_t)((hex[2u * n] % 32 + 9) % 25 * 16 + (hex[2u * n + 1u] % 32 + 9) % 25);
    build.ns = ns;
    custom(build);
    claim(chan, req);
    pl330_budget(M, 0u);                        /* nothing runs: the addresses are only numbers
                                                 * 아무것도 실행하지 않으므로 주소는 숫자일 뿐이다. */
    kw_sim_dma_any(1);
    CHECK(kw_dma_start(with_flags(flags), chan, x) == KW_OK);
    CHECK(memcmp(prog(chan), want, n) == 0);
    CHECK(M->last_go == (chan << 24 | (ns ? 0x00A20000u : 0x00A00000u)) && M->ch[chan].pc == data()->prog_bus + PL330_PROG_BYTES * chan);
    CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left == x->len && M->last_kill == (0x00010001u | chan << 8));
    finish();
}

/* The programs were run and taken apart by a second interpreter, which shares no line with the driver or with the model; the
 * same bytes are in tests/tools/test_kwpl330.py.
 * 드라이버나 모델과 코드를 한 줄도 공유하지 않는 별도 인터프리터로 프로그램을 실행하고 역어셈블했다.
 * tests/tools/test_kwpl330.py에도 같은 바이트가 있다. */
static void test_golden(void)
{
    if (KW_CFG_DMA_CHANNELS < 8)
        return;
    golden(0u, 0u, 0u, 0u, &(struct kw_dma_xfer){ .src = 0x80001000u, .dst = 0x80002000u, .len = 65536u, .width = 4u },
           "bc0200000000bc0000100080bc0200200080bc01f5417d00200322ff04083c02380613340000");
    golden(1u, 0u, 1u, 3u, &(struct kw_dma_xfer){ .src = 0x40001000u, .dst = 0x80003000u, .len = 4102u,
                                                  .dir = KW_DMA_DEV_TO_MEM, .width = 1u, .burst = 4u },
           "bc0200000000bc0000100040bc0200300080bc013043cc003518200322ff321827180b133c06380a2000321827180b1338062001301825180913380613340800");
    golden(0u, 0u, 2u, 5u, &(struct kw_dma_xfer){ .src = 0x80004000u, .dst = 0x40002000u, .len = 64u,
                                                  .dir = KW_DMA_MEM_TO_DEV, .width = 4u, .burst = 1u },
           "bc0200000000bc0000400080bc0200200040bc01050141003528200f302805292813380613341000");
    /* the longest one
     * 가장 긴 프로그램 */
    golden(1u, PL330_F_PERIPH_BURST, 6u, 31u, &(struct kw_dma_xfer){ .src = 0x40001004u, .dst = 0x80005000u,
           .len = (300u * 8u + 3u) * 4u, .dir = KW_DMA_DEV_TO_MEM, .width = 4u, .burst = 8u },
           "bc0200000000bc0004100040bc0200500080bc017443dd0035f8200022ff32f827f80b133c06380a202b32f827f80b13"
           "3806bc012443c90032f827f80b13343000");
}

/* ---- every shape of a program, run by the interpreter ----------------------------------------------------------------
 * 인터프리터로 모든 형태의 프로그램 실행 */
static uint32_t longest, ran;

/* Bytes of the program of a channel: the buffer was full of EMPTY before.
 * 채널 프로그램의 바이트 수. 버퍼는 처음에 EMPTY로 가득 채워 두었다. */
static uint32_t length(uint32_t chan)
{
    uint32_t n = sizeof data()->prog[0] * (PL330_SLOTS - chan);

    while (n > 0u && prog(chan)[n - 1u] == EMPTY)
        n--;
    return n;
}

static void transfer(uint32_t flags, uint32_t dir, uint32_t width, uint32_t burst, uint32_t units)
{
    const uint32_t chan = chan_of(dir), len = units * width, moved0 = M->stores;
    const int good = dir == KW_DMA_MEM_TO_MEM || kw_dma_burst(DMA, width, burst) == (burst != 0u ? burst : 1u);
    struct suite_bus b = map_both(len);
    struct kw_dma_xfer x = { .src = b.src, .dst = b.dst, .len = len, .dir = (uint8_t)dir, .width = (uint8_t)width,
                             .burst = (uint8_t)burst };
    uint32_t fed = 0u, got = 0u, more = 1u, n, wrong = 0u, i;
    int r;

    if (dir == KW_DMA_DEV_TO_MEM)
        x.src = KW_DT_DMADEV0_REG_BASE + DMADEV_DATA;
    if (dir == KW_DMA_MEM_TO_DEV)
        x.dst = KW_DT_DMADEV0_REG_BASE + DMADEV_DATA;
    /* Without DMAFLUSHP nobody drops what an interface remembers of the transfer before: the peripheral has to behave.
     * DMAFLUSHP가 없으면 인터페이스에 남은 이전 전송 상태를 지우지 않으므로 주변 장치가 올바르게 동작해야 한다. */
    if ((flags & PL330_F_NO_FLUSHP) != 0u)
        memset(M->iface, 0, sizeof M->iface);
    M->burst_only = (flags & PL330_F_PERIPH_BURST) != 0u;
    if (dir != KW_DMA_MEM_TO_MEM)
        dmadev_shape(&dma_bench_dev, width, DMADEV_DEPTH_MAX, burst != 0u && good ? burst : 1u);
    dmadev_requests(&dma_bench_dev, dir == KW_DMA_DEV_TO_MEM, dir == KW_DMA_MEM_TO_DEV);
    kw_dma_sync_for_cpu(data()->prog_bus, sizeof data()->prog, KW_DMA_TO_DEVICE);
    memset(data()->prog, EMPTY, sizeof data()->prog);
    kw_dma_sync_for_device(data()->prog_bus, sizeof data()->prog, KW_DMA_TO_DEVICE);
    cb_clear();
    dma_bench_mark();
    r = kw_dma_start(with_flags(flags), chan, &x);
    if (!good || width > dma_bench_caps.max_width) {
        CHECK(r == KW_EINVAL && length(chan) == 0u);
        unmap_both(&b);
        return;
    }
    n = length(chan);
    CHECK(r == KW_OK && n <= 65u && prog(chan)[n - 1u] == 0u);
    longest = n > longest ? n : longest;
    while (more != 0u) {
        more = dir == KW_DMA_DEV_TO_MEM && fed < units ? dmadev_feed(&dma_bench_dev, src + fed * width, units - fed) : 0u;
        fed += more;
        dma_bench_run();
        if (dir == KW_DMA_MEM_TO_DEV)
            got += more = dmadev_drain(&dma_bench_dev, dst + got * width, DMADEV_DEPTH_MAX);
    }
    dmadev_requests(&dma_bench_dev, 0, 0);
    CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == len && M->stores > moved0);
    if (dir == KW_DMA_MEM_TO_DEV) {             /* dst has been mapped, but only for a transfer that did not use it
                                                 * dst는 매핑했지만 dst를 사용하지 않은 전송에 대해서만 매핑했다. */
        for (i = 0u; i < len; i++)
            wrong += dst[i] != src[i];
        CHECK(got == units && wrong == 0u);
        unmap_both(&b);
    } else {
        unmap_both(&b);
        CHECK(arrived(len, KW_DMA_SIZE(len) + 64u));
    }
    ran++;
}

static void test_sweep(void)
{
    static const uint16_t units[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16, 17, 18, 21, 24, 31, 32, 33, 47, 48, 63,
                                      64, 65, 100, 127, 128, 129, 200, 255, 256, 257, 300, 511, 512, 513, 1027 };
    static const uint8_t bursts[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 255 };
    static const uint16_t mfifo[] = { 2, 16, 128 };
    struct bench_pl330_build build = common;
    uint32_t i, k, flags, dir, width;

    longest = ran = 0u;
    for (i = 0u; i < sizeof mfifo / sizeof mfifo[0]; i++) {
        build.lines = mfifo[i];
        build.ns = i & 1u;
        build.bus = dma_bench_caps.max_width;   /* of the area / 이 테스트 영역의 값 */
        custom(build);
        take_all();
        for (flags = 0u; flags < 4u; flags++)
            for (dir = KW_DMA_MEM_TO_MEM; dir <= KW_DMA_DEV_TO_MEM; dir++)
                for (width = 1u; width <= (dir == KW_DMA_MEM_TO_MEM ? 8u : 4u); width *= 2u)
                    for (k = 0u; k < 19u * 40u; k++) {
                        if (dir == KW_DMA_MEM_TO_MEM && (k / 40u != 0u || flags != 0u))
                            break;              /* a copy knows no burst and no quirk
                                                 * 복사에서는 버스트와 하드웨어 특성을 고려하지 않는다. */
                        transfer(flags, dir, width, bursts[k / 40u], units[k % 40u]);
                    }
        CHECK(M->max_lines <= build.lines && kw_sim_violations == 0u);
        finish();
    }
    CHECK(ran > 10000u && longest >= 58u);
}

/* Peripherals whose data register the simulated peripheral cannot be: 8 bytes wide, or for 65,791 bursts. Memory stands in for
 * it, and the test holds the levels of interface 10.
 * 데이터 레지스터 폭이 8바이트이거나 버스트가 65,791개여서 모의 주변 장치로는 표현할 수 없는 경우다. 메모리로 대신하고
 * 테스트가 인터페이스 10의 신호 레벨을 유지한다. */
static void test_limit(void)
{
    const uint32_t width = dma_bench_caps.max_width, req = 10u;
    uint32_t dir, units, i, wrong, chan = COPY;
    struct kw_dma_xfer x;
    struct suite_bus b;
    int r;

    custom((struct bench_pl330_build){ 8u, 32u, 8u, 0u, 128u, width, 3u });
    claim(chan, req);
    kw_sim_req_set(NULL, 2u * req, 0);
    kw_sim_req_set(NULL, 2u * req + 1u, 1);
    for (dir = KW_DMA_MEM_TO_DEV; dir <= KW_DMA_DEV_TO_MEM; dir++)
        for (units = 65790u; units <= 65792u; units++) {
            b = map_both(units * width);
            cb_clear();
            dma_bench_mark();
            x = (struct kw_dma_xfer){ .src = b.src, .dst = b.dst, .len = b.len, .dir = (uint8_t)dir, .width = (uint8_t)width };
            r = kw_dma_start(DMA, chan, &x);
            dma_bench_run();
            CHECK(units > 65791u ? r == KW_ENOMEM && cb.calls == 0u && dma_bench_written() == 0u :
                                   r == KW_OK && cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == b.len);
            unmap_both(&b);
            for (i = 0u, wrong = 0u; i < b.len && units <= 65791u && dir == KW_DMA_DEV_TO_MEM; i++)
                wrong += dst[i] != src[i % width];
            if (units <= 65791u && dir == KW_DMA_MEM_TO_DEV)
                wrong += memcmp(dst, src + b.len - width, width) != 0 || dst[width] != EMPTY;
            CHECK(wrong == 0u);
        }
    finish();
}

/* Several channels at a time share the MFIFO, and none of them takes the lines of another.
 * 여러 채널이 동시에 MFIFO를 공유하며 다른 채널의 라인을 쓰지 않는다. */
static void test_together(void)
{
    struct bench_pl330_build build = common;
    struct kw_dma_xfer x;
    struct suite_bus b;
    uint32_t chan, n;

    build.lines = 18u;
    build.nevents = 32u;
    custom(build);
    n = dma_bench_caps.nchan;
    for (chan = 0u; chan < n; chan++)
        claim(chan, 0u);
    b = map_both(n * 512u);
    pl330_budget(M, 0u);
    for (chan = 0u; chan < n; chan++) {
        x = (struct kw_dma_xfer){ .src = b.src + chan * 512u, .dst = b.dst + chan * 512u, .len = 500u + 4u * (chan & 1u),
                                  .width = (uint8_t)(chan & 1u ? 1u : 4u) };
        CHECK(kw_dma_start(DMA, chan, &x) == KW_OK);
    }
    M->step = 1u;
    dma_bench_run();
    CHECK(cb.calls == n && cb.status == KW_OK && M->max_lines > 1u && M->max_lines <= build.lines);
    unmap_both(&b);
    for (chan = 0u; chan < n; chan++)
        CHECK(memcmp(dst + chan * 512u, src + chan * 512u, 500u) == 0 && dst[chan * 512u + 508u] == EMPTY);
    finish();
}

/* Units for a fixed address that are narrower than the bus take a line of the MFIFO each: a burst has no more of them than the
 * share has lines, or a store waits for data that never fit.
 * 고정 주소에서 버스 폭보다 좁은 단위는 MFIFO 라인을 하나씩 차지한다. 버스트의 단위 수는 할당된 라인 수 이하여야 한다. 넘으면
 * 저장 명령이 들어갈 공간도 없던 데이터를 기다린다. */
static void test_narrow(void)
{
    static const struct { uint32_t lines, nchan, bus; } builds[] = {
        { 8u, 1u, 4u }, { 4u, 1u, 8u }, { 16u, 2u, 16u }, { 64u, 8u, 8u }, { 9u, 8u, 4u }, { 24u, 8u, 4u }, { 16u, 1u, 4u }
    };
    struct bench_pl330_build build;
    struct suite_bus b;
    uint32_t i, dir, width, burst, got, more, share;

    for (i = 0u; i < sizeof builds / sizeof builds[0]; i++) {
        build = common;
        build.lines = builds[i].lines;
        build.nchan = builds[i].nchan;
        build.bus = builds[i].bus;
        share = build.lines / build.nchan;
        custom(build);
        claim(0u, dma_bench_caps.dev_tx_req);
        for (dir = KW_DMA_MEM_TO_MEM; dir <= KW_DMA_MEM_TO_DEV; dir++)
            for (width = 1u; width <= 4u; width *= 2u) {
                burst = kw_dma_burst(DMA, width, 16u);
                CHECK(burst <= (share > 0u ? share : 1u));
                b = map_both(200u * width);
                cb_clear();
                M->max_lines = 0u;
                CHECK(launch(0u, dir, &b, width, burst, dir == KW_DMA_MEM_TO_MEM ? KW_DMA_F_DST_FIXED : 0u) == KW_OK);
                for (got = 0u, more = 1u; more != 0u; got += more) {
                    dma_bench_run();
                    more = dir == KW_DMA_MEM_TO_DEV ? dmadev_drain(&dma_bench_dev, dst + got * width, DMADEV_DEPTH_MAX) : 0u;
                }
                CHECK(cb.calls == 1u && cb.status == KW_OK && M->max_lines <= (share > 0u ? share : 1u));
                unmap_both(&b);
                if (dir == KW_DMA_MEM_TO_DEV)       /* dst has been mapped for the other direction only: its content is lost
                                                     * dst는 반대 방향으로만 매핑했으므로 내용이 사라진다. */
                    CHECK(got == 200u);
                else
                    CHECK(memcmp(dst, src + 199u * width, width) == 0 && dst[width] == EMPTY);
            }
        finish();
    }
}

/* ---- what the driver makes of the configuration registers --------------------------------------------------------------
 * 드라이버가 구성 레지스터를 해석하는 방법 */
static void test_builds(void)
{
    static const struct { uint32_t lines, nchan, bus, burst4, bytes; } mfifo[] = {
        { 2u, 8u, 4u, 1u, 4u }, { 16u, 8u, 4u, 1u, 4u }, { 24u, 8u, 4u, 2u, 8u }, { 1024u, 8u, 16u, 16u, 2032u },
        { 1024u, 1u, 16u, 16u, 16368u }, { 100u, 7u, 8u, 8u, 104u }
    };
    struct bench_pl330_build build = common;
    struct kw_dma_xfer x = { .src = KW_DT_DMADEV0_REG_BASE, .dst = 0x80000000u, .len = 64u, .dir = KW_DMA_DEV_TO_MEM, .width = 4u };
    uint32_t i;

    for (i = 0u; i < sizeof mfifo / sizeof mfifo[0]; i++) {
        build = common;
        build.lines = mfifo[i].lines;
        build.nchan = mfifo[i].nchan;
        build.bus = mfifo[i].bus;
        custom(build);
        CHECK(data()->ctlr.burst_bytes == mfifo[i].bytes && kw_dma_burst(DMA, 4u, 255u) == mfifo[i].burst4);
        claim(0u, 3u);
        x.burst = (uint8_t)(2u * mfifo[i].burst4);
        CHECK(kw_dma_start(DMA, 0u, &x) == KW_EINVAL);
        finish();
    }
    for (i = 0u; i < 4u; i++) {
        build = common;
        build.rev = i;
        if (i == 0u) {
            CHECK(probe(build) == KW_ENOTSUP);
            probe_failed(KW_ENOTSUP);
            continue;
        }
        CHECK(probe(build) == KW_OK && kw_dev_is_ready(DMA));
        CHECK(kw_sim_dma_live() == 1u && BENCH_PL330_CLOCKS == (KW_DT_CLASS_CLOCK != 0));
        DMA->drv->remove(DMA);
        CHECK(kw_sim_dma_live() == 0u && BENCH_PL330_CLOCKS == 0 && kw_sim_violations == 0u && M->inten == 0u);
    }
    /* the event of a channel is what it cannot do without
     * 채널에는 해당 이벤트가 꼭 필요하다. */
    build = common;
    build.nevents = 2u;
    custom(build);
    CHECK(data()->ctlr.nchan == 2u && kw_dma_request(DMA, 2u, 0u, NULL, NULL) == KW_EINVAL && M->inten == 3u);
    finish();
    /* a request interface that the hardware does not have, and hardware without any
     * 하드웨어에 지정한 요청 인터페이스가 없는 경우와 요청 인터페이스가 하나도 없는 경우 */
    build = common;
    build.nperiph = 4u;
    custom(build);
    claim(0u, 4u);
    claim(1u, 3u);
    x.burst = 0u;
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    pl330_budget(M, 0u);
    kw_sim_dma_any(1);
    CHECK(kw_dma_start(DMA, 0u, &x) == KW_EINVAL && dma_bench_accesses() == 0u && kw_dma_start(DMA, 1u, &x) == KW_OK);
    finish();
    build.nperiph = 0u;
    custom(build);
    claim(0u, 0u);
    kw_sim_dma_any(1);
    CHECK(kw_dma_start(DMA, 0u, &x) == KW_EINVAL);
    finish();
#if KW_DT_CLASS_CLOCK
    dmaclk_refuse = 1;
    CHECK(probe(common) == KW_ETIMEOUT);
    probe_failed(KW_ETIMEOUT);
    fresh(0u, 0u);
    CHECK(kw_pm_suspend() == KW_OK && BENCH_PL330_CLOCKS == 0 && kw_pm_resume() == 0 && BENCH_PL330_CLOCKS == 1);
    CHECK(kw_sim_dma_live() == 1u);             /* the programs keep their mapping / 프로그램의 매핑을 유지한다. */
    finish();
    CHECK(BENCH_PL330_CLOCKS == 0);
#endif
}

static void test_quirks(void)
{
    struct kw_dma_xfer x = { .src = KW_DT_DMADEV0_REG_BASE, .dst = 0x80000000u, .len = 12u, .dir = KW_DMA_DEV_TO_MEM, .width = 4u };
    uint32_t flags;

    custom(common);
    claim(RX_CHAN, dma_bench_caps.dev_req);
    pl330_budget(M, 0u);
    kw_sim_dma_any(1);
    for (flags = 0u; flags < 4u; flags++) {
        const uint8_t *p = prog(RX_CHAN) + 24;

        CHECK(kw_dma_start(with_flags(flags), RX_CHAN, &x) == KW_OK);
        CHECK((p[0] == 0x35u) == ((flags & PL330_F_NO_FLUSHP) == 0u));
        p += p[0] == 0x35u ? 2 : 0;
        CHECK(p[0] == 0x20u && p[2] == ((flags & PL330_F_PERIPH_BURST) != 0u ? 0x32u : 0x30u));
        CHECK(kw_dma_stop(DMA, RX_CHAN, NULL) == KW_OK);
    }
    finish();
}

/* ---- what an earlier image has left -----------------------------------------------------------------------------------
 * 이전 이미지가 남긴 상태 */
static uint32_t enabled, looks;
static void after_enable(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value;
    enabled |= is_write && addr == KW_DT_DMA0_REG_BASE + 0x020u;
    looks += enabled && !is_write && addr == KW_DT_DMA0_REG_BASE + 0x028u;     /* the handler / 핸들러 */
}

static void leftovers(struct pl330_model *m)
{
    enabled = looks = 0u;
    kw_sim_watch(after_enable, NULL);
    m->inten = 0x100005u;
    m->ris = 0x100009u;                         /* events 0 and 20 as interrupts, event 3 without its enable bit
                                                 * 이벤트 0과 20은 인터럽트로 쓰고 이벤트 3은 활성화 비트가 꺼져 있다. */
    pl330_preset_running(m, 7u, 0x1000u);       /* above the slots of an area that has fewer
                                                 * slot 수가 더 적은 테스트 영역의 범위를 벗어난다. */
    pl330_preset_running(m, 0u, 0x1000u);
    pl330_preset_fault(m, 2u, PL330M_F_READ);
    pl330_preset_manager_fault(m);
}
static void unkillable(struct pl330_model *m) { pl330_preset_running(m, 3u, 0x1000u); pl330_stuck(m, 1); }
static void deaf(struct pl330_model *m) { pl330_preset_manager_fault(m); m->dbg_delay = PL330M_FOREVER; }
/* The DMAGO of somebody else waits in the debug interface, which does not take it.
 * 다른 쪽에서 보낸 DMAGO가 디버그 인터페이스에서 대기 중이며 인터페이스가 받아들이지 않는다. */
static void pending(struct pl330_model *m)
{
    m->dbg0 = 0x03A00000u;
    m->dbg1 = 0x1000u;
    m->dbg_busy = 1u;
    m->dbg_left = m->dbg_delay = PL330M_FOREVER;
}

static void test_leftovers(void)
{
    struct bench_pl330_build build = common;
    uint32_t i, running = 0u;

    build.nevents = 32u;                        /* more than channels: nobody but the probe looks at the others
                                                 * 채널 수보다 많다. 나머지는 probe에서만 확인한다. */
    bench_pl330_prepare = leftovers;
    custom(build);
    bench_pl330_prepare = NULL;
    for (i = 0u; i < 8u; i++)
        running += M->ch[i].state != PL330M_STOPPED;
    CHECK(running == 0u && M->mgr_state == PL330M_STOPPED && M->ris == 0u && M->inten == (1u << dma_bench_caps.nchan) - 1u);
    CHECK(enabled == 1u && looks == 0u && kw_irq_spurious == 0u && dma_bench_line() == 0);
    kw_sim_watch(NULL, NULL);
    finish();
    bench_pl330_prepare = unkillable;
    CHECK(probe(common) == KW_EIO);
    probe_failed(KW_EIO);
    bench_pl330_prepare = deaf;
    CHECK(probe(common) == KW_EIO);
    probe_failed(KW_EIO);
    bench_pl330_prepare = pending;              /* it would start a thread behind the back of the driver
                                                 * 드라이버가 모르는 사이에 스레드를 시작하게 된다. */
    CHECK(probe(common) == KW_EIO);
    probe_failed(KW_EIO);
    bench_pl330_prepare = NULL;
    custom(common);                             /* the same behind a sleep / 절전 후에도 같은 경우를 검사한다. */
    CHECK(kw_pm_suspend() == KW_OK);
    pending(M);
    CHECK(kw_pm_resume() != 0 && kw_dev_error(DMA) == KW_EIO && BENCH_PL330_CLOCKS == 0);
    finish();
}

/* The programs stay mapped if the controller does not say that it has stopped. The driver core removes a driver only when no
 * channel is claimed or lost, so this is a controller that breaks behind the last release.
 * 컨트롤러가 정지를 확인해 주지 않으면 프로그램의 매핑을 유지한다. 드라이버 코어는 확보한 채널이나 잃어버린 채널이 없을 때만
 * 드라이버를 제거하므로 여기서는 마지막 채널을 반납한 뒤 컨트롤러가 고장 난다. */
static void test_remove(void)
{
    uint32_t i;

    for (i = 0u; i < 3u; i++) {
        custom(common);
        if (i == 0u) {
            pl330_preset_running(M, 3u, 0x1000u);
            pl330_stuck(M, 1);
        } else if (i == 1u) {
            pending(M);
        }
        DMA->drv->remove(DMA);
        CHECK(kw_sim_dma_live() == (i < 2u ? 1u : 0u) && BENCH_PL330_CLOCKS == 0 && kw_sim_violations == 0u);
        CHECK((data()->prog_bus != 0u) == (i < 2u));
        if (i < 2u)
            kw_dma_unmap(data()->prog, sizeof data()->prog, KW_DMA_TO_DEVICE, data()->prog_bus);
    }
}

/* ---- the debug interface ------------------------------------------------------------------------------------------------
 * 디버그 인터페이스 */
static void take_now(void *arg)
{
    (void)arg;
    pl330_debug_take(M);
    M->dbg_delay = 1u;
}

static void test_debug(void)
{
    uint32_t n, late = 0u, in_time = 0u, never = 0u, left = 0x5A5Au;
    struct suite_bus b;
    int r;

    custom(common);
    claim(COPY, 0u);
    claim(RX_CHAN, dma_bench_caps.dev_req);
    b = map_both(256u);
    M->dbg_delay = 5u;
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK);
    cb_clear();
    /* it takes nothing any more: the DMAGO stays pending. The transfer counts as started, and nobody gets rid of the channel,
     * the program and the buffers before the controller has taken the instruction.
     * 더 이상 명령을 받지 않아 DMAGO가 대기 상태로 남는다. 전송은 시작한 것으로 보며 컨트롤러가 명령을 받기 전에는 채널과
     * 프로그램, 버퍼를 해제할 수 없다. */
    M->dbg_delay = PL330M_FOREVER;
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK && prog(COPY)[0] == 0u && M->gos == 1u);
    CHECK(kw_dma_status(DMA, COPY, &left) == KW_DMA_BUSY && left == 256u);  /* the registers are those of the first transfer
         * 첫 번째 전송의 레지스터 값이다. */
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_EBUSY);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    CHECK(launch(RX_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 0u, 0u) == KW_ETIMEOUT && dma_bench_writes() == 0u);
    CHECK(kw_dma_status(DMA, RX_CHAN, NULL) == KW_OK);
    left = 0x5A5Au;
    CHECK(kw_dma_stop(DMA, COPY, &left) == KW_ETIMEOUT && left == 0x5A5Au);
    CHECK(kw_dma_release(DMA, COPY) == KW_ETIMEOUT && DMA->state->refs == 2u && DMA->drv->suspend(DMA) == KW_EBUSY);
    CHECK(kw_dma_request(DMA, COPY, 0u, NULL, NULL) == KW_EBUSY);
    n = M->loads;
    take_now(NULL);
    dma_bench_run();
    CHECK(M->gos == 2u && M->loads == n && M->ch[COPY].state == PL330M_STOPPED && cb.calls == 0u);
    claim(COPY, 0u);                            /* taken over / 채널을 넘겨받았다. */
    CHECK(DMA->state->refs == 2u);
    unmap_both(&b);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 1u);

    /* the DMAGO is taken at every register access of the start from the one behind it on: the whole transfer or nothing
     * DMAGO 직후부터 시작 절차의 레지스터 접근 지점마다 DMAGO를 받아 보며 전송이 전부 이루어지거나 전혀 이루어지지 않는지
     * 검사한다. */
    for (n = 1u; n < 400u && never == 0u; n++) {
        M->dbg_delay = PL330M_FOREVER;
        b = map_both(256u);
        cb_clear();
        kw_sim_at_access(n, take_now, NULL);
        r = launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u);
        kw_sim_at_access(1u, NULL, NULL);
        CHECK(r == KW_OK);
        dma_bench_run();
        left = 0x5A5Au;
        if (cb.calls != 0u) {
            in_time++;
            CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == 256u);
            CHECK(kw_dma_stop(DMA, COPY, &left) == KW_OK && left == 0u);
            pl330_budget(M, 0u);                /* nothing of it reaches the next transfer, also if the start had given up
                                                 * 시작을 포기한 경우에도 다음 전송에는 아무 영향이 없다. */
            CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
            CHECK(kw_dma_stop(DMA, COPY, &left) == KW_OK && left == 256u);
        } else {
            if (M->dbg_busy != 0u) {            /* the hook has not come at all / 훅이 한 번도 호출되지 않았다. */
                never++;
                CHECK(kw_dma_stop(DMA, COPY, &left) == KW_ETIMEOUT);
                take_now(NULL);
                dma_bench_run();
            } else {
                late++;
            }
            CHECK(dma_bench_written() == 0u && kw_dma_stop(DMA, COPY, &left) == KW_EIO && left == 0x5A5Au && cb.calls == 0u);
        }
        unmap_both(&b);
        r = (int)cb.calls;
        left = M->loads;
        M->dbg_delay = 1u;
        dma_bench_run();
        CHECK(M->loads == left && dma_bench_refused() == 0u && M->ch[COPY].state == PL330M_STOPPED && cb.calls == (uint32_t)r);
    }
    CHECK(in_time > 10u && late > 0u && never != 0u);
    finish();
}

static void refuse_go(void *arg) { (void)arg; pl330_preset_manager_fault(M); }

/* The manager thread refuses the DMAGO.
 * 관리자 스레드가 DMAGO를 거부한다. */
static void test_manager_fault(void)
{
    struct suite_bus b;
    uint32_t n, refused = 0u;

    custom(common);
    claim(COPY, 0u);
    b = map_both(256u);
    for (n = 1u; n < 12u; n++) {
        kw_sim_at_access(n, refuse_go, NULL);
        cb_clear();
        if (launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_EIO) {
            refused++;
            CHECK(kw_dma_status(DMA, COPY, NULL) == KW_OK && M->mgr_state == PL330M_STOPPED);
            dma_bench_run();
            CHECK(cb.calls == 0u);
        }
        dma_bench_run();
        kw_sim_at_access(1u, NULL, NULL);
        pl330_debug_take(M);
        M->mgr_state = PL330M_STOPPED;
        CHECK(kw_dma_stop(DMA, COPY, NULL) == KW_OK);
    }
    CHECK(refused != 0u);
    unmap_both(&b);
    finish();
}

/* ---- faults of a channel ------------------------------------------------------------------------------------------------
 * 채널 결함 */
static void no_abort_line(struct pl330_model *m) { m->irq_abort = 0u; }

/* The bus faults between the state snapshot for residue and the kill.
 * 잔여량을 계산하려고 상태를 기록한 뒤 강제로 종료하기 전에 버스 결함이 발생한다. */
static void fault_at_stop(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value;
    if (!is_write && addr == KW_DT_DMA0_REG_BASE + 0x100u) {
        kw_sim_watch(NULL, NULL);
        pl330_preset_fault(M, COPY, PL330M_F_READ);
    }
}

static void test_channel_fault(void)
{
    struct suite_bus b;
    uint32_t side, left = 0x5A5Au;

    custom(common);
    claim(COPY, 0u);
    for (side = 0u; side < 2u; side++) {
        b = map_both(256u);
        cb_clear();
        dma_bench_fail((side == 0u ? b.src : b.dst) + 100u, 4u);
        CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
        dma_bench_run();
        dma_bench_fail(0u, 0u);
        CHECK(cb.calls == 1u && cb.status == KW_EIO && M->ch[COPY].state == PL330M_STOPPED && dma_bench_line() == 0);
#if KW_CFG_DRIVER_DEBUG
        /* the model clears the fault type with the kill: the driver has looked before
         * 모델은 강제 종료 때 결함 유형을 지운다. 드라이버는 그 전에 확인했다. */
        CHECK(data()->fault[0] == (side == 0u ? PL330M_F_READ : PL330M_F_WRITE) && M->ch[COPY].ftr == 0u);
        /* a failed write stops the thread behind its store, perhaps some instructions later
         * 쓰기에 실패하면 저장 명령 뒤에 스레드가 멈춘다. 명령을 몇 개 더 실행한 뒤일 수도 있다. */
        CHECK(side == 0u ? prog(COPY)[data()->fault[1] - data()->prog_bus] == 0x04u :
                           data()->fault[1] - data()->prog_bus >= 24u && data()->fault[1] - data()->prog_bus < 64u);
#endif
        unmap_both(&b);
    }
    finish();
    /* nobody hears irq_abort: the time-out of the consumer finds the fault
     * irq_abort를 아무도 받지 못한다. 사용자가 타임아웃으로 결함을 발견한다. */
    bench_pl330_prepare = no_abort_line;
    custom(common);
    bench_pl330_prepare = NULL;
    claim(COPY, 0u);
    b = map_both(256u);
    dma_bench_fail(b.dst + 100u, 4u);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 0u && kw_dma_status(DMA, COPY, NULL) == KW_DMA_BUSY && M->ch[COPY].state == PL330M_FAULTING);
    CHECK(kw_dma_stop(DMA, COPY, &left) == KW_EIO && left == 0x5A5Au && M->ch[COPY].state == PL330M_STOPPED);
    dma_bench_fail(0u, 0u);
    unmap_both(&b);
    finish();
    custom(common);
    claim(COPY, 0u);
    b = map_both(256u);
    pl330_budget(M, 0u);
    dma_bench_hold(1);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    kw_sim_watch(fault_at_stop, NULL);
    CHECK(kw_dma_stop(DMA, COPY, &left) == KW_EIO && left == 0x5A5Au);
    kw_sim_watch(NULL, NULL);
    dma_bench_hold(0);
    CHECK(cb.calls == 0u && M->ch[COPY].state == PL330M_STOPPED);
    unmap_both(&b);
    finish();
    /* the program cannot be fetched
     * 프로그램을 가져올 수 없다. */
    custom(common);
    claim(COPY, 0u);
    b = map_both(256u);
    dma_bench_fail(data()->prog_bus, 64u);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_EIO);
    dma_bench_fail(0u, 0u);
    unmap_both(&b);
    finish();
}

/* Faults that cannot be removed, of two channels at once: each consumer hears of its own once, the handler does not wait for
 * the debug interface again and again, and the line goes off for good.
 * 두 채널에서 동시에 지울 수 없는 결함이 발생한다. 각 사용자는 자신의 결함만 한 번 통지받고 핸들러는 디버그 인터페이스를
 * 반복해서 기다리지 않는다. 인터럽트 라인은 완전히 꺼진다. */
static void test_stuck_fault(void)
{
    struct suite_bus b;
    uint64_t t0;

    custom(common);
    claim(COPY, 0u);
    claim(RX_CHAN, 0u);
    b = map_both(256u);
    dma_bench_fail(b.src, 4u);
    pl330_budget(M, 0u);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    CHECK(launch(RX_CHAN, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    M->dbg_delay = PL330M_FOREVER;
    dma_bench_run();
    kw_sim_time_advance(1u);
    dma_bench_fail(0u, 0u);
    CHECK(cb.calls == 2u && cb.status == KW_EIO && dma_bench_line() == 1);
    CHECK(kw_irq_spurious == 1u);               /* irq_abort / irq_abort 인터럽트 */
    t0 = kw_sim_time_us();
    CHECK(DMA->drv->isr(DMA) == 0 && kw_sim_time_us() - t0 <= KW_CFG_DMA_TIMEOUT_US / 10u);
    unmap_both(&b);
    b = map_both(256u);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_EBUSY && cb.calls == 2u);
    take_now(NULL);                             /* it answers again / 다시 응답한다. */
    dma_bench_run();
    cb_clear();
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK && kw_dma_wait(DMA, COPY, 1000u) == KW_OK && cb.calls == 1u);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));
    finish();
}

/* ---- the end of a program -------------------------------------------------------------------------------------------------
 * 프로그램 종료 */
static uint32_t clears_running;
static void at_clear(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value;
    if (is_write && addr == KW_DT_DMA0_REG_BASE + 0x02Cu && M->ch[COPY].state != PL330M_STOPPED)
        clears_running++;
}

static void test_end(void)
{
    static const uint32_t delay[] = { 0u, 3u, 7u, 12u, 30u };
    struct suite_bus b;
    uint32_t i, k;

    custom(common);
    claim(COPY, 0u);
    k = M->kills;
    M->step = 1u;                               /* the event is there before the thread has come to its DMAEND
                                                 * 스레드가 DMAEND에 도달하기 전에 이벤트가 발생한다. */
    for (i = 0u; i < 3u; i++) {                 /* it gets the time for it: nobody kills it
                                                 * 도달할 시간을 주고 강제로 종료하지 않는다. */
        M->end_delay = delay[i];
        b = map_both(256u);
        cb_clear();
        CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
        while (cb.calls == 0u && kw_sim_time_us() < 100000u)
            kw_sim_time_advance(1u);
        CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK && M->kills == k);
        while (cb.calls == 1u && kw_sim_time_us() < 100000u)
            kw_sim_time_advance(1u);
        CHECK(cb.calls == 2u && cb.status == KW_OK);
        unmap_both(&b);
        kw_sim_time_advance(10u);
    }
    M->step = 64u;
    for (i = 0u; i < sizeof delay / sizeof delay[0]; i++) {
        M->end_delay = delay[i];
        b = map_both(256u);
        for (k = 0u; k < 3u; k++) {             /* each start follows the callback at once / 매번 콜백 직후에 시작한다. */
            cb_clear();
            CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
            while (cb.calls == 0u && kw_sim_time_us() < 100000u)
                kw_sim_time_advance(1u);
            CHECK(cb.calls == 1u && cb.status == KW_OK);
        }
        unmap_both(&b);
        CHECK(arrived(256u, 320u));
    }
    /* the DMAEND never ends
     * DMAEND가 끝나지 않는다. */
    M->end_delay = PL330M_FOREVER;
    b = map_both(256u);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_EBUSY);
    M->ch[COPY].delay = M->end_delay = 1u;
    dma_bench_run();
    /* an event is dropped when nothing can raise it again
     * 이벤트를 다시 발생시킬 수 없을 때 지운다. */
    clears_running = 0u;
    dma_bench_hold(1);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    M->end_delay = 5u;
    while ((M->ris & 1u) == 0u && kw_sim_time_us() < 200000u)
        kw_sim_time_advance(1u);
    kw_sim_watch(at_clear, NULL);
    CHECK(M->ch[COPY].state == PL330M_COMPLETING && kw_dma_stop(DMA, COPY, &k) == KW_OK && k == 0u);
    kw_sim_watch(NULL, NULL);
    CHECK(clears_running == 0u && M->ris == 0u);
    dma_bench_hold(0);
    unmap_both(&b);
    finish();
}

/* ---- how much is left: a stop at every instruction ------------------------------------------------------------------------
 * 남은 전송량 검사. 모든 명령어에서 정지 */
/* The kill is taken `later` ticks after it was asked for, and the thread goes on until then. slow: how many writes leave the
 * queue per tick (0: at once); the kill drops what is still in it. The buffers are the same for all stops, so the address
 * registers always start with the end of the transfer before.
 * 강제 종료 요청은 later 틱 후에 받아들이며 그때까지 스레드가 계속 실행된다. slow는 틱마다 큐에서 나가는 쓰기 수다(0이면 즉시
 * 처리). 강제 종료하면 큐에 남은 쓰기는 버린다. 정지할 때마다 같은 버퍼를 쓰므로 주소 레지스터의 초깃값은 항상 이전 전송의
 * 끝이다. */
static void stops(uint32_t dir, uint32_t units, uint32_t burst, uint32_t later, uint32_t slow)
{
    const uint32_t chan = chan_of(dir), len = 4u * units;
    const uint32_t over = dir == KW_DMA_MEM_TO_MEM ? len : 4u * (burst != 0u ? burst : 1u);     /* what may be written, too
         * 추가로 쓸 수도 있는 양 */
    uint32_t k, left = len, now, written, at_start = 0u, complete = 0u;
    struct suite_bus b = map_both(len);

    M->step = 1u;
    M->slow = slow;
    dma_bench_hold(1);
    for (k = 0u; complete < 3u && k < 400u; k++) {
        M->dbg_delay = 0u;
        cb_clear();
        CHECK(launch(chan, dir, &b, 4u, burst, 0u) == KW_OK);
        for (now = 0u; now < k; now++)
            kw_sim_time_advance(1u);
        CHECK(kw_dma_status(DMA, chan, &now) == KW_DMA_BUSY && now <= len);
        written = dma_bench_written();
        CHECK(len - now <= written && written <= len - now + over && (now != 0u || written == len));
        M->dbg_delay = later;
        left = 0x5A5Au;
        CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left <= len && cb.calls == 0u && (M->ris & M->inten) == 0u);
        written = dma_bench_written();
        CHECK(len - left <= written && written <= len - left + over && (left != 0u || written == len));
        at_start += left == len;
        complete += left == 0u;
    }
    CHECK(complete == 3u && at_start >= (later > 4u ? 0u : 4u - later));
    M->dbg_delay = 1u;
    M->step = 64u;
    M->slow = 0u;
    dma_bench_hold(0);
    unmap_both(&b);
    CHECK(dir == KW_DMA_MEM_TO_DEV || arrived(len, len + 64u));
}

/* A peripheral that has stopped to ask, as every receive with a time-out ends: the stop knows exactly what has arrived. And the
 * next request comes at every register access of the stop: what the thread makes of it before the kill is never promised.
 * 타임아웃으로 수신이 끝날 때처럼 주변 장치가 요청을 멈추면 정지할 때 도착한 양을 정확히 안다. 정지 절차의 레지스터 접근
 * 지점마다 다음 요청을 보내 본다. 강제로 종료하기 전에 스레드가 이 요청을 어떻게 처리할지는 보장하지 않는다. */
static uint32_t request_dir, requests;
static void request_now(void *arg)
{
    static uint8_t unit[4u * DMADEV_DEPTH_MAX];
    uint32_t burst = *(const uint32_t *)arg;

    requests += request_dir == KW_DMA_DEV_TO_MEM ? dmadev_feed(&dma_bench_dev, src, burst) :
                                                   dmadev_drain(&dma_bench_dev, unit, burst);
    kw_sim_time_advance(2u);
}

static void waiting(uint32_t dir, uint32_t burst, uint32_t later, uint32_t slow)
{
    const uint32_t chan = chan_of(dir), len = 4u * 64u, fed = 4u * burst * 3u;
    uint32_t n, left, before = 0u, moved, asked;
    struct suite_bus b;

    for (n = 0u, asked = 1u; asked != 0u; n++) {
        b = map_both(len);
        cb_clear();
        CHECK(launch(chan, dir, &b, 4u, burst, 0u) == KW_OK);
        dmadev_shape(&dma_bench_dev, 4u, 3u * burst, burst);    /* empty; it takes or has three bursts
                                                                 * 비어 있다. 버스트 세 개를 받거나 가지고 있다. */
        if (dir == KW_DMA_DEV_TO_MEM)
            CHECK(dmadev_feed(&dma_bench_dev, src, 3u * burst) == 3u * burst);
        dma_bench_run();
        before = dma_bench_written();
        CHECK(before == fed && M->ch[chan].state == PL330M_WAIT_PERIPH);
        CHECK(kw_dma_status(DMA, chan, &left) == KW_DMA_BUSY && left == len - fed);
        M->step = 1u;
        M->slow = slow;
        M->dbg_delay = later;
        request_dir = dir;
        requests = 0u;
        if (n != 0u)
            kw_sim_at_access(n, request_now, &burst);
        CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK);
        asked = n == 0u ? 1u : requests;        /* 0: the stop has fewer accesses / 0이면 정지할 때 접근 횟수가 더 적다. */
        kw_sim_at_access(1u, NULL, NULL);
        moved = dma_bench_written();
        CHECK(len - left <= moved && moved <= len - left + 4u * burst && (requests != 0u || left == len - fed));
        M->step = 64u;
        M->slow = 0u;
        M->dbg_delay = 1u;
        dma_bench_run();
        unmap_both(&b);
    }
    CHECK(n > 6u);
}

static void test_waiting(void)
{
    uint32_t dir, later;

    custom(common);
    take_all();
    for (dir = KW_DMA_MEM_TO_DEV; dir <= KW_DMA_DEV_TO_MEM; dir++)
        for (later = 0u; later < 6u; later++) {
            waiting(dir, 1u, later, later % 2u);
            waiting(dir, 4u, later, later % 2u);
            waiting(dir, 4u, later, 1u - later % 2u);
        }
    finish();
}

/* Erratum 784573 of r1p0 and r1p1, as kw/drivers/dma.h tells the consumer: behind the stop of a burst transfer that waited, the
 * single requests of a transfer that is shorter than one burst are not heard. Burst 1 and whole bursts are not affected.
 * kw/drivers/dma.h에서 사용자에게 설명한 r1p0과 r1p1의 정오표 784573이다. 대기 중인 버스트 전송을 정지한 뒤 버스트 하나보다
 * 짧은 전송을 하면 단일 요청을 받지 못한다. 버스트 크기가 1이거나 온전한 버스트로만 구성된 경우에는 영향이 없다. */
static void test_erratum(void)
{
    static const struct { uint32_t stopped, burst, units, works; } cases[] = {
        { 4u, 4u, 3u, 0u }, { 4u, 1u, 3u, 0u }, { 4u, 4u, 8u, 1u }, { 1u, 1u, 3u, 1u }, { 1u, 4u, 3u, 1u }
    };
    struct bench_pl330_build build = common;
    struct suite_bus b;
    uint32_t i, left;

    build.rev = 2u;
    for (i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
        custom(build);
        M->erratum_784573 = 1u;
        claim(RX_CHAN, dma_bench_caps.dev_req);
        b = map_both(64u);
        CHECK(launch(RX_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, cases[i].stopped, 0u) == KW_OK);
        dmadev_shape(&dma_bench_dev, 4u, DMADEV_DEPTH_MAX, cases[i].stopped);       /* the data do not come
             * 데이터가 오지 않는다. */
        dma_bench_run();
        CHECK(kw_dma_stop(DMA, RX_CHAN, &left) == KW_OK && left == 64u);
        unmap_both(&b);
        b = map_both(4u * cases[i].units);
        cb_clear();
        CHECK(launch(RX_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, cases[i].burst, 0u) == KW_OK);
        dma_bench_run();
        CHECK(cb.calls == cases[i].works);
        CHECK(kw_dma_stop(DMA, RX_CHAN, &left) == KW_OK && left == (cases[i].works ? 0u : 4u * cases[i].units));
        unmap_both(&b);
        finish();
    }
}

/* The same buffers again behind a transfer that is complete. The address registers show their end, as if everything were done,
 * until the thread has executed its moves.
 * 전송을 완료한 뒤 같은 버퍼를 다시 쓴다. 스레드가 이동 명령을 실행할 때까지 주소 레지스터에는 모든 전송이 끝난 것처럼 버퍼의
 * 끝이 표시된다. */
static void again(uint32_t dir)
{
    const uint32_t chan = chan_of(dir), len = 64u;
    uint32_t k, now, left;
    struct suite_bus b = map_both(len);

    for (k = 0u; k < 5u; k++) {
        M->step = 64u;
        cb_clear();
        CHECK(launch(chan, dir, &b, 4u, 4u, 0u) == KW_OK);
        dma_bench_run();
        CHECK(cb.calls == 1u && cb.status == KW_OK && dma_bench_written() == len);
        M->step = 1u;
        M->dbg_delay = 0u;
        CHECK(launch(chan, dir, &b, 4u, 4u, 0u) == KW_OK);
        for (now = 0u; now < k; now++)
            kw_sim_time_advance(1u);
        CHECK(kw_dma_status(DMA, chan, &now) == KW_DMA_BUSY && now == len);
        CHECK(kw_dma_stop(DMA, chan, &left) == KW_OK && left == len && dma_bench_written() == 0u && cb.calls == 1u);
        M->dbg_delay = 1u;
    }
    M->step = 64u;
    unmap_both(&b);
}

static void test_stops(void)
{
    uint32_t dir, later;

    custom(common);
    take_all();
    for (dir = KW_DMA_MEM_TO_MEM; dir <= KW_DMA_DEV_TO_MEM; dir++)
        for (later = 0u; later < 6u; later++) {
            stops(dir, 32u, 8u, later, 0u);
            stops(dir, 35u, 8u, later, 0u);     /* with a tail of single units / 끝에 단일 단위가 남는 경우 */
            stops(dir, 7u, 1u, later, 0u);
            stops(dir, 35u, 8u, later, 1u);
            stops(dir, 7u, 1u, later, 1u);
        }
    for (dir = KW_DMA_MEM_TO_MEM; dir <= KW_DMA_DEV_TO_MEM; dir++)
        again(dir);
    finish();
}

/* The hardware has not confirmed a stop in time and does it later.
 * 하드웨어가 제때 정지를 확인하지 않고 나중에 확인한다. */
static void test_late_stop(void)
{
    uint32_t left = 0x5A5Au, later;
    struct suite_bus b;

    custom(common);
    take_all();
    b = map_both(256u);
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u);
    /* the same buffers again, and not one instruction runs: the address register shows the end of the buffer, but nothing has
     * been written
     * 같은 버퍼를 다시 쓰고 명령은 하나도 실행하지 않는다. 주소 레지스터는 버퍼의 끝을 가리키지만 아무것도 쓰지 않았다. */
    for (later = 0u; later < 2u; later++) {
        cb_clear();
        pl330_budget(M, 0u);
        CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
        if (later)
            pl330_stuck(M, 1);                  /* the kill is taken, and Killing does not end
                                                 * 강제 종료 명령을 받았지만 Killing 상태가 끝나지 않는다. */
        else
            M->dbg_delay = PL330M_FOREVER;      /* the kill is not taken / 강제 종료 명령을 받지 않는다. */
        CHECK(kw_dma_stop(DMA, COPY, &left) == KW_ETIMEOUT && left == 0x5A5Au);
        CHECK(kw_dma_stop(DMA, COPY, &left) == KW_ETIMEOUT && left == 0x5A5Au);
        pl330_stuck(M, 0);
        take_now(NULL);
        dma_bench_run();
        CHECK(M->ch[COPY].state == PL330M_STOPPED && dma_bench_written() == 0u && cb.calls == 0u);
        CHECK(kw_dma_stop(DMA, COPY, &left) == KW_OK && left == 256u);
        left = 0x5A5Au;
    }
    /* the transfer ends while the stop gives up: its end is still reported, and only once
     * 정지를 포기하는 동안 전송이 끝난다. 종료는 여전히 한 번만 보고된다. */
    CHECK(launch(COPY, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    M->dbg_delay = PL330M_FOREVER;
    M->end_delay = 200u;
    M->step = 1u;
    dma_bench_hold(1);
    M->dbg0 = 0x00010301u;                      /* the interface is busy with the kill of another channel,
                                                 * 인터페이스가 다른 채널의 강제 종료를 처리하느라 사용 중이다. */
    M->dbg_busy = 1u;                           /* which it does not take / 해당 명령을 받아들이지 않는다. */
    CHECK(kw_dma_stop(DMA, COPY, &left) == KW_ETIMEOUT && left == 0x5A5Au);
    take_now(NULL);
    dma_bench_run();
    CHECK(cb.calls == 0u && dma_bench_written() == 256u && M->ch[COPY].state == PL330M_STOPPED);
    dma_bench_hold(0);
    CHECK(cb.calls == 1u && cb.status == KW_OK && kw_dma_status(DMA, COPY, NULL) == KW_OK);
    CHECK(kw_dma_stop(DMA, COPY, &left) == KW_OK && left == 0u && cb.calls == 1u);
    unmap_both(&b);
    CHECK(arrived(256u, 320u));
    finish();
}

/* ---- rings: the handler starts every round --------------------------------------------------------------------------------
 * 링. 핸들러가 매 회차를 시작한다. */
#if KW_CFG_DMA_CYCLIC
static void test_rounds(void)
{
    struct suite_bus b;
    uint32_t round, left = 0u, gos;

    custom(common);
    claim(RX_CHAN, dma_bench_caps.dev_req);
    b = map_both(64u);
    M->end_delay = 2u;
    CHECK(launch(RX_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    for (round = 1u; round <= 5u; round++) {
        dma_bench_run();
        CHECK(cb.calls == round && cb.status == KW_OK && M->gos == round + 1u);
        CHECK(kw_dma_status(DMA, RX_CHAN, &left) == KW_DMA_BUSY && left == 64u);
        CHECK(dmadev_feed(&dma_bench_dev, src, 16u) == 16u);
    }
    /* between two rounds: the event is there, and nobody has served it
     * 두 회차 사이에 이벤트가 발생했고 아직 아무도 처리하지 않았다. */
    dma_bench_hold(1);
    dma_bench_run();
    CHECK(cb.calls == 5u && (M->ris >> RX_CHAN & 1u) != 0u);
    CHECK(kw_dma_stop(DMA, RX_CHAN, &left) == KW_OK && left == 0u && (M->ris >> RX_CHAN & 1u) == 0u);
    gos = M->gos;
    dma_bench_hold(0);
    CHECK(dmadev_feed(&dma_bench_dev, src, 16u) == 16u);
    dma_bench_run();
    CHECK(cb.calls == 5u && M->gos == gos);
    /* the DMAGO of the next round is not taken: the ring is silent and keeps its buffer until a stop finds it gone
     * 다음 회차의 DMAGO를 받지 않는다. 정지 절차에서 명령이 사라진 것을 확인할 때까지 링은 통지 없이 버퍼를 유지한다. */
    cb_clear();
    CHECK(launch(RX_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    M->dbg_delay = PL330M_FOREVER;
    dma_bench_run();
    CHECK(cb.calls == 1u && cb.status == KW_OK && kw_dma_status(DMA, RX_CHAN, &left) == KW_DMA_BUSY && left == 64u);
    left = 0x5A5Au;
    CHECK(kw_dma_stop(DMA, RX_CHAN, &left) == KW_ETIMEOUT);
    take_now(NULL);
    CHECK(dmadev_feed(&dma_bench_dev, src, 16u) == 16u);
    dma_bench_run();
    CHECK(cb.calls == 1u && M->ch[RX_CHAN].state == PL330M_STOPPED && dma_bench_written() == 64u);
    CHECK(kw_dma_stop(DMA, RX_CHAN, &left) == KW_EIO && left == 0x5A5Au);
    unmap_both(&b);
    dma_bench_run();
    CHECK(cb.calls == 1u && dma_bench_refused() == 0u);
    /* no round can start, because the interface is busy with the kill of another channel: the ring ends with an error
     * 인터페이스가 다른 채널의 강제 종료로 사용 중이어서 한 회차도 시작할 수 없다. 링은 오류로 끝난다. */
    b = map_both(64u);
    cb_clear();
    CHECK(launch(RX_CHAN, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, KW_DMA_F_CYCLIC) == KW_OK);
    pl330_budget(M, 0u);
    kw_sim_time_advance(3u);                    /* its DMAGO is taken / 해당 DMAGO를 받아들인다. */
    M->dbg_left = PL330M_FOREVER;
    M->dbg0 = 0x00010301u;
    M->dbg_busy = 1u;
    dma_bench_run();
    CHECK(cb.calls == 2u && cb.status == KW_EIO && kw_dma_status(DMA, RX_CHAN, NULL) == KW_EIO);
    unmap_both(&b);
    take_now(NULL);
    dma_bench_run();
    CHECK(cb.calls == 2u && dma_bench_refused() == 0u && M->ch[RX_CHAN].state == PL330M_STOPPED);
    finish();
}
#else
static void test_rounds(void) { }
#endif

void dma_bench_extra(void)
{
    test_failed_resume_remove();
    test_golden();
    test_sweep();
    test_limit();
    test_together();
    test_narrow();
    test_builds();
    test_quirks();
    test_leftovers();
    test_remove();
    test_debug();
    test_manager_fault();
    test_channel_fault();
    test_stuck_fault();
    test_end();
    test_stops();
    test_waiting();
    test_erratum();
    test_late_stop();
    test_rounds();
}
