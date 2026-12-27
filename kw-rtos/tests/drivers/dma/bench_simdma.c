/* The bench of the synthetic DMA controller. See dma_bench.h.
 * 가상 DMA 컨트롤러 테스트 환경. dma_bench.h 참고 */
#include <kw/device.h>
#include "devicetree_generated.h"
#include "dma_bench.h"
#include "dmatest.h"
#include "simdma.h"
#include "simdma_model.h"

#define REQ_LEVELS 8u           /* request r of the controller has the levels REQ_LEVELS + 2 r and + 1
                                 * 컨트롤러 요청 r의 레벨은 REQ_LEVELS + 2 r과 거기에 1을 더한 값이다. */
#define DEV_REQ    3u           /* as in simdma.overlay.dts / simdma.overlay.dts와 같다. */
#define DEV_TX_REQ 4u

static struct simdma_model model;

/* Builds of the hardware. 0: 8 channels, 64-bit bus, bursts up to 16 units. 1, a derived chip: 4 channels, so without the one
 * for copies, a 32-bit bus and 8 bytes per burst.
 * 하드웨어 구성 0은 채널 8개, 64비트 버스, 최대 16단위 버스트다. 파생 칩인 1은 채널이 4개여서 복사용 채널이 없고 32비트 버스에
 * 버스트당 8바이트다. */
static const struct { uint32_t nchan, bursts, burst_bytes, bus64; } builds[2] = {
    { 8u, 0x1Fu, 64u, 1u },
    { 4u, 0x05u, 8u, 0u },
};

void dma_bench_reset(uint32_t variant)
{
    struct kw_sim_model_cfg cfg = {
        .irq = { KW_DT_DMA0_IRQ },
        .param = { builds[variant].nchan, builds[variant].bursts, builds[variant].burst_bytes, builds[variant].bus64, REQ_LEVELS },
    };

    dma_bench_begin(sizeof(struct simdma_data), REQ_LEVELS + 2u * DEV_REQ, REQ_LEVELS + 2u * DEV_TX_REQ);
    simdma_model_init(&model, &dma_bench_env, &cfg);
    dma_bench_map(KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE, &simdma_model_ops, &model);
    dma_bench_caps = (struct dma_bench_caps){
        .nchan = builds[variant].nchan < KW_CFG_DMA_CHANNELS ? builds[variant].nchan : KW_CFG_DMA_CHANNELS,
        .burst_bytes = (uint16_t)builds[variant].burst_bytes, .bursts = (uint8_t)builds[variant].bursts,
        .max_width = builds[variant].bus64 ? 8u : 4u, .mem_chan = 6u, .dev_chan = 1u, .dev_req = DEV_REQ, .dev_tx_req = DEV_TX_REQ,
        .lost_on_stop = SIMDMA_BURST - 1u,
    };
    dma_bench_probe();
}

void dma_bench_run(void)
{
    uint32_t limit = 100000u;                   /* a ring between two memories never ends
                                                 * 두 메모리 사이의 링 전송은 끝나지 않는다. */
    uint64_t before;

    simdma_budget(&model, ~0u);
    do {
        before = simdma_progress(&model);
        kw_sim_time_advance(1u);
    } while (simdma_progress(&model) != before && --limit != 0u);
    if (limit == 0u)
        kw_sim_violation("bench_simdma: the controller does not come to an end", 0u, 0u);
}

void dma_bench_step(uint32_t units)
{
    uint64_t before;

    simdma_budget(&model, units);
    while (units != 0u) {
        before = simdma_progress(&model);
        kw_sim_time_advance(1u);
        if (simdma_progress(&model) == before)
            return;
    }
}

void dma_bench_stuck(int on) { simdma_stuck(&model, on); }
