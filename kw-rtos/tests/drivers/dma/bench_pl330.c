/* The bench of the DMA-330. See dma_bench.h and bench_pl330.h.
 * DMA-330 테스트 환경. dma_bench.h와 bench_pl330.h 참고 */
#include <kw/device.h>
#include "devicetree_generated.h"
#include "bench_pl330.h"
#include "dma/pl330.h"
#include "dma_bench.h"
#include "dmatest.h"

#define REQ_LEVELS  0u          /* request interface r has the levels REQ_LEVELS + 2 r and + 1
                                 * 요청 인터페이스 r의 레벨은 REQ_LEVELS + 2 r과 거기에 1을 더한 값이다. */
#define DEV_REQ     3u          /* as in the overlays / 오버레이와 같다. */
#define DEV_TX_REQ  4u
#define MEM_CHAN    (KW_DT_DMA_SLOTS - 1u)      /* likewise the highest channel that the devicetree names
                                                 * devicetree에서 지정한 가장 높은 채널도 마찬가지다. */

struct pl330_model bench_pl330;
struct bench_pl330_build bench_pl330_custom;
void (*bench_pl330_prepare)(struct pl330_model *m);

/* Variant 0 and 1. The areas together have both widths of the bus, both security states and every revision that the driver
 * takes. Variant 1, a derived chip, has fewer channels, or fewer events, than MEM_CHAN needs, and another share of the MFIFO.
 * 변형 0과 1. 각 영역을 합치면 두 버스 폭, 두 보안 상태, 드라이버가 지원하는 모든 리비전을 다룬다. 파생 칩인 변형 1은 채널이나
 * 이벤트 수가 MEM_CHAN에 필요한 수보다 적고 MFIFO 할당량도 다르다. */
static const struct bench_pl330_build builds[2] = {
#if MEM_CHAN < 4
    { 4u, 8u, 4u, 0u, 16u, 4u, 2u },
    { 8u, 8u, 2u, 1u, 64u, 4u, 2u },
#elif KW_CFG_DMA_CYCLIC
    { 8u, 32u, 16u, 0u, 128u, 8u, 3u },
    { 4u, 8u, 4u, 1u, 16u, 4u, 2u },
#else
    { 8u, 32u, 8u, 1u, 128u, 4u, 1u },
    { 4u, 8u, 4u, 0u, 16u, 4u, 3u },
#endif
};

/* The wires between the peripheral and the request interfaces. A peripheral whose threshold is one unit raises single requests
 * only: for it "a whole burst can be served" says no more than "one unit can be served".
 * 주변 장치와 요청 인터페이스를 잇는 선들이다. 임계값이 한 단위인 장치는 단일 요청만 올린다. 이때 한 버스트를 처리할 수 있다는
 * 말은 한 단위를 처리할 수 있다는 뜻과 같다. */
static int req_get(void *host, uint32_t req)
{
    if (dma_bench_dev.threshold == 1u && (req == dma_bench_dev.rx.line || req == dma_bench_dev.tx.line))
        return 0;
    return dma_bench_env.req_get(host, req);
}

void dma_bench_reset(uint32_t variant)
{
    const struct bench_pl330_build *b = variant < 2u ? &builds[variant] : &bench_pl330_custom;
    struct kw_sim_model_cfg cfg = {
        .param = { PL330M_CR0(b->nchan, b->nperiph, b->nevents, b->ns), PL330M_CRD(b->lines, b->bus), b->rev, REQ_LEVELS },
    };
    static struct kw_sim_env env;
    uint32_t n = b->nchan < b->nevents ? b->nchan : b->nevents, share = b->lines / b->nchan;

    env = dma_bench_env;
    env.req_get = req_get;
#if KW_DT_CLASS_CLOCK
    dmaclk_enables = 0;
#endif
    cfg.irq[0] = KW_DT_DMA0_IRQ;
#ifdef KW_DT_DMA0_IRQ_8
    cfg.irq[1] = KW_DT_DMA0_IRQ_8;
    cfg.param[4] = b->nevents < 8u ? b->nevents : 8u;       /* the chip has lines for the first eight only
                                                             * 칩에는 앞의 여덟 개에만 선이 있다. */
#else
    cfg.irq[1] = KW_DT_DMA0_IRQ;
    cfg.param[5] = 1u;
#endif
    dma_bench_begin(sizeof(struct pl330_data), REQ_LEVELS + 2u * DEV_REQ, REQ_LEVELS + 2u * DEV_TX_REQ);
    pl330_model_init(&bench_pl330, &env, &cfg);
    if (bench_pl330_prepare != NULL)
        bench_pl330_prepare(&bench_pl330);
    dma_bench_map(KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE, &pl330_model_ops, &bench_pl330);
    dma_bench_caps = (struct dma_bench_caps){
        .nchan = n < KW_CFG_DMA_CHANNELS ? n : KW_CFG_DMA_CHANNELS,
        /* A channel gets its share of the MFIFO less the line that an unaligned destination costs, but at least one line. A
         * copy has at most 65,791 bursts, more than any length of the suite needs.
         * 채널의 MFIFO 할당량에서 정렬되지 않은 목적지에 필요한 한 줄을 빼되 최소 한 줄은 준다. 복사는 최대 65,791버스트로
         * 테스트에서 필요한 어떤 길이보다도 크다. */
        .burst_bytes = (uint16_t)((share > 1u ? share - 1u : 1u) * b->bus),
        .bursts = share >= 16u ? 0x1Fu : share >= 8u ? 0x0Fu : share >= 4u ? 0x07u : share >= 2u ? 0x03u : 0x01u,
        .max_width = b->bus > 4u ? 8u : 4u, .mem_chan = MEM_CHAN, .dev_chan = 1u, .dev_req = DEV_REQ, .dev_tx_req = DEV_TX_REQ,
        .lost_on_stop = 4u, .over_on_stop = 4u,             /* one burst: 4 units in the cases that stop a transfer
                                                             * 한 버스트. 전송을 멈추는 테스트에서는 4단위다. */
        .over_on_copy = 255u,                               /* the write queue: up to 16 bursts of 16 units
                                                             * 쓰기 큐는 16단위씩 최대 16버스트다. */
        .ring_by_irq = 1u, .extra_us = 8u,                  /* what a start gives the DMAEND of the transfer before
                                                             * 새 시작이 이전 전송의 DMAEND에 주는 시간 */
    };
    dma_bench_probe();
}

void dma_bench_run(void)
{
    uint32_t limit = 100000u;                   /* a ring between two memories never ends
                                                 * 두 메모리 사이의 링 전송은 끝나지 않는다. */
    uint64_t before;

    pl330_budget(&bench_pl330, PL330M_FOREVER);
    do {
        before = bench_pl330.progress;
        kw_sim_time_advance(1u);
    } while (bench_pl330.progress != before && --limit != 0u);
    if (limit == 0u)
        kw_sim_violation("bench_pl330: the controller does not come to an end", 0u, 0u);
}

void dma_bench_step(uint32_t units)
{
    uint64_t before;

    pl330_budget(&bench_pl330, units);
    while (units != 0u) {
        before = bench_pl330.progress;
        kw_sim_time_advance(1u);
        if (bench_pl330.progress == before)
            return;
    }
}

void dma_bench_stuck(int on) { pl330_stuck(&bench_pl330, on); }
