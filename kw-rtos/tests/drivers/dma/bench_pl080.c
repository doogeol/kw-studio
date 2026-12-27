/* The bench of the PL080 and the PL081: which of them, and where it is wired, comes from the devicetree. See dma_bench.h.
 * PL080과 PL081 테스트 환경. 사용할 컨트롤러와 연결 위치는 devicetree에서 정한다. dma_bench.h 참고 */
#include <string.h>
#include <kw/device.h>
#include <kw/dtcfg/dmatest.h>
#include <kw/dtcfg/pl080.h>
#include "clock/clk_reg.h"
#include "devicetree_generated.h"
#include "dma/pl080.h"
#include "bench_pl080.h"
#include "dma_bench.h"

#define REQ_LEVELS 8u           /* request line r has the levels REQ_LEVELS + 2 r and + 1
                                 * 요청선 r의 레벨은 REQ_LEVELS + 2 r과 거기에 1을 더한 값이다. */
#define DEV_TX_REQ 4u
#define GATE_REG   0x10u        /* as in pl080.overlay.dts / pl080.overlay.dts와 같다. */
#define GATE_BIT   5u

struct pl080_model pl080_hw;
struct clk_reg_model pl080_clk;
uint32_t pl080_bench_corrupted;
#if defined(PL080_BENCH_ERRATA)
struct pl080_bench_knobs pl080_bench_knobs = { 1u, 1u, 3u, 2u };
#else
struct pl080_bench_knobs pl080_bench_knobs;
#endif

int pl080_clock_on(void) { return clk_reg_model_bit(&pl080_clk, GATE_REG, GATE_BIT); }

/* A register access without the bus clock hangs a real bus.
 * 버스 클록 없이 레지스터에 접근하면 실제 버스가 멈춘다. */
static void clocked(uint32_t off)
{
    if (!pl080_clock_on())
        dma_bench_env.violation(dma_bench_env.host, "bench_pl080: access while the clock is off, offset", off, 0u);
}

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    clocked(off);
    return pl080_model_ops.read(model, off, width);
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t value)
{
    clocked(off);
    pl080_model_ops.write(model, off, width, value);
}

static void tick(void *model)
{
    pl080_model_ops.tick(model);
}

void dma_bench_reset(uint32_t variant)
{
    static const struct kw_sim_model_ops ops = { rd, wr, tick };
    static struct kw_sim_region clock_region;
    const struct pl080_cfg *cfg = kw_dev_dma0.cfg;
    const struct dmatest_cfg *user = kw_dev_dmatest0.cfg;
    uint32_t part = cfg->periph_id & 0xFFu, hardware;
    const int two_lines = variant == PL080_BENCH_TWO_LINES;
    struct kw_sim_model_cfg model = { .param = { part, REQ_LEVELS, 0u, 0u } };
    struct kw_sim_model_cfg none = { .irq = { 0u } };

    model.irq[0] = two_lines ? 0u : KW_DT_DMA0_IRQ;
    model.irq[1] = two_lines ? KW_DT_DMA0_IRQ_1 : 0u;
    model.irq[2] = two_lines ? KW_DT_DMA0_IRQ_2 : 0u;
    if (variant == PL080_BENCH_4_CHANNELS && part == 0x80u)
        model.param[3] = 0x09u;
    else if (variant == PL080_BENCH_OTHER_PART)
        model.param[0] = part ^ 1u;
    else if (variant == PL080_BENCH_ONE_MASTER)
        model.param[3] = 0x02u;
    else if (variant == PL080_BENCH_16_CHANNELS)
        model.param[3] = 0x0Bu;
    else if (variant == PL080_BENCH_REVISION_0)
        model.param[2] = 0x04u;

    dma_bench_begin(sizeof(struct pl080_data), REQ_LEVELS + 2u * user->dma_dev_req, REQ_LEVELS + 2u * DEV_TX_REQ);
    memset(kw_dev_clk0.data, 0, sizeof(struct clk_reg_data));
    clk_reg_model_init(&pl080_clk, &kw_sim_host_env, &none);
    clock_region = (struct kw_sim_region){ KW_DT_CLK0_REG_BASE, KW_DT_CLK0_REG_SIZE, &clk_reg_model_ops, &pl080_clk, "clk0" };
    if (kw_sim_bus_map(&clock_region) != KW_OK)
        kw_sim_violation("bench_pl080: no place for the clock controller", clock_region.base, clock_region.size);
    pl080_bench_corrupted += pl080_model_get(&pl080_hw, PL080_COUNT_CORRUPTED);
    pl080_model_init(&pl080_hw, &dma_bench_env, &model);
    pl080_model_set(&pl080_hw, PL080_KNOB_ERRATUM_756021, pl080_bench_knobs.erratum_756021);
    pl080_model_set(&pl080_hw, PL080_KNOB_TC_EVERY_BLOCK, pl080_bench_knobs.tc_every_block);
    pl080_model_set(&pl080_hw, PL080_KNOB_TC_LEAD, pl080_bench_knobs.tc_lead);
    pl080_model_set(&pl080_hw, PL080_KNOB_DISABLE_DELAY, pl080_bench_knobs.disable_delay);
    dma_bench_map(KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE, &ops, &pl080_hw);

    hardware = part == 0x81u ? 2u : variant == PL080_BENCH_4_CHANNELS ? 4u : 8u;
    dma_bench_caps = (struct dma_bench_caps){
        .nchan = hardware < KW_CFG_DMA_CHANNELS ? hardware : KW_CFG_DMA_CHANNELS,
        .max_units = 4095u * (KW_CFG_PL080_LLI + 1u),
        .ring_units = KW_CFG_PL080_LLI > 0 ? 4095u * KW_CFG_PL080_LLI : 1u,     /* 1: without items there is no ring
             * 1이면 목록 항목 없이는 링을 만들 수 없다. */
        .burst_bytes = 0xFFFFu, .bursts = 0xFDu, .max_width = 4u,
        .mem_chan = user->dma_mem_chan, .dev_chan = user->dma_dev_chan, .dev_req = user->dma_dev_req, .dev_tx_req = DEV_TX_REQ,
        .lost_on_stop = PL080_MODEL_FIFO,
    };
    dma_bench_probe();
}

void dma_bench_run(void)
{
    uint32_t limit = 100000u, before;           /* a ring between two memories never ends
                                                 * 두 메모리 사이의 링 전송은 끝나지 않는다. */

    pl080_model_set(&pl080_hw, PL080_KNOB_BUDGET, ~0u);
    do {
        before = pl080_model_get(&pl080_hw, PL080_COUNT_PROGRESS);
        kw_sim_time_advance(1u);
    } while (pl080_model_get(&pl080_hw, PL080_COUNT_PROGRESS) != before && --limit != 0u);
    if (limit == 0u)
        kw_sim_violation("bench_pl080: the controller does not come to an end", 0u, 0u);
}

void dma_bench_step(uint32_t units)
{
    uint32_t before;

    pl080_model_set(&pl080_hw, PL080_KNOB_BUDGET, units);
    while (units != 0u) {
        before = pl080_model_get(&pl080_hw, PL080_COUNT_PROGRESS);
        kw_sim_time_advance(1u);
        if (pl080_model_get(&pl080_hw, PL080_COUNT_PROGRESS) == before)
            return;
    }
}

void dma_bench_stuck(int on) { pl080_model_set(&pl080_hw, PL080_KNOB_DISABLE_DELAY, on ? ~0u : pl080_bench_knobs.disable_delay); }
