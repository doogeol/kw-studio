/* The bench of the DMA-250. See dma_bench.h. How the chip is wired follows from the node dma0: with a "context" region its
 * build has 32 channels and a bus of 64 bits, without one 8 channels and 32 bits.
 * DMA-250 테스트 환경(dma_bench.h 참고). 칩의 연결은 dma0 노드로 정한다. "context" 영역이 있으면 채널 32개, 버스 64비트이고
 * 없으면 채널 8개, 버스 32비트다. */
#include <string.h>
#include <kw/device.h>
#include "devicetree_generated.h"
#include <kw/dtcfg/dma250.h>
#include "bench_dma250.h"
#include "dma_bench.h"
#include "dma/dma250.h"

#define REQ_LEVELS 0u           /* channel n has the request levels REQ_LEVELS + 4 n ... + 3
                                 * 채널 n의 요청 레벨은 REQ_LEVELS + 4 n부터 거기에 3을 더한 값까지다. */
#define MEM_CHAN   6u           /* as in dma250.overlay.dts / dma250.overlay.dts와 같다. */
#define DEV_CHAN   1u
#define DEV_PRIO   3u

struct dma250_model bench_dma250;
struct ram_model bench_dma250_context;

/* ---- the clock ----
 * 클록 */
#ifdef KW_DT_CLK0_REG_BASE
#include "clk_reg_model.h"
#include "clock/clk_reg.h"

static struct clk_reg_model clocks;

static void clock_reset(void)
{
    static struct kw_sim_region region;
    static const struct kw_sim_model_cfg none;

    clk_reg_model_init(&clocks, &kw_sim_host_env, &none);
    memset(kw_dev_clk0.data, 0, sizeof(struct clk_reg_data));
    region = (struct kw_sim_region){ KW_DT_CLK0_REG_BASE, KW_DT_CLK0_REG_SIZE, &clk_reg_model_ops, &clocks, "clk0" };
    if (kw_sim_bus_map(&region) != KW_OK)
        kw_sim_violation("bench_dma250: the bus refuses the clock controller", region.base, region.size);
}
int bench_dma250_clock(void) { return clk_reg_model_bit(&clocks, 0x10u, 3u); }     /* as in dma250_tied.overlay.dts
     * dma250_tied.overlay.dts와 같다. */
#else
static void clock_reset(void) { }
int bench_dma250_clock(void) { return 1; }
#endif

static void clocked(uint32_t off)
{
    if (!bench_dma250_clock())
        dma_bench_env.violation(dma_bench_env.host, "bench_dma250: access while the clock of the controller is off, offset", off, 0u);
}
static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    clocked(off);
    return dma250_model_ops.read(model, off, width);
}
static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    clocked(off);
    dma250_model_ops.write(model, off, width, v);
}
static void tick(void *model) { dma250_model_ops.tick(model); }

/* The combined line, or the first of the channel lines.
 * 통합 선 또는 채널별 선 중 첫 번째 */
static void lines(uint32_t irq[4])
{
    uint32_t line, n = 0u, first = 0u;

    for (line = KW_DT_NUM_IRQS; line-- > 0u; )
        if (kw_irq_devs[line] == &kw_dev_dma0) {
            first = line;
            n++;
        }
    irq[n == 1u ? 0 : 1] = first;
}

void dma_bench_reset(uint32_t variant)
{
    static const struct kw_sim_model_ops ops = { rd, wr, tick };
    static struct kw_sim_region context;
    const struct dma250_cfg *node = kw_dev_dma0.cfg;
    const int large = node->ctx_base != 0u;
    const uint32_t nchan = variant == 1u ? 4u : large ? 32u : 8u;
    const uint32_t bus_log2 = variant == 1u || !large ? 2u : 3u;
    const uint32_t ntrig = variant == DMA250_NO_TRIGGERS ? 0u : nchan < 16u ? nchan : 16u;
    const uint32_t fifo = variant == 1u ? 2u : large ? 4u : 1u;
    const int boot = variant == DMA250_BOOTED || variant == DMA250_NEVER_STOPS;
    struct kw_sim_model_cfg cfg = {
        .param = { nchan, bus_log2, ntrig, variant == DMA250_TRUSTZONE, REQ_LEVELS, !large, fifo, (uint32_t)boot },
    };
    const struct kw_sim_model_cfg ram = { .param = { 0xA5u } };
    uint32_t chan;

    dma_bench_begin(sizeof(struct dma250_data), REQ_LEVELS + 4u * DEV_CHAN, REQ_LEVELS + 4u * DEV_CHAN + 2u);
    lines(cfg.irq);
    dma250_model_init(&bench_dma250, &dma_bench_env, &cfg);
    if (variant == DMA250_OTHER_REVISION)
        bench_dma250.iidr |= 0x12000u;
    if (variant == DMA250_OTHER_PRODUCT)
        bench_dma250.iidr = 0x3A00043Bu;
    if (variant == DMA250_NEVER_STOPS)
        dma250_model_stop_delay(&bench_dma250, ~0u);
    for (chan = 0u; chan < nchan && variant == DMA250_LEFT_FLAGS; chan++) {
        bench_dma250.ch[chan].intren = 3u;
        bench_dma250.ch[chan].status = 0x00010001u;         /* STAT_DONE and its interrupt / STAT_DONE과 해당 인터럽트 */
    }
    if (variant == DMA250_STALE_ERROR)
        bench_dma250.status |= 1u << 20;
    dma_bench_map(KW_DT_DMA0_REG_BASE, DMA250_MODEL_SIZE, &ops, &bench_dma250);
    clock_reset();
    ram_model_init(&bench_dma250_context, &kw_sim_host_env, &ram);
    if (large && variant != DMA250_NO_CONTEXT_RAM) {
        context = (struct kw_sim_region){ node->ctx_base, node->ctx_size, &ram_model_ops, &bench_dma250_context, "context" };
        if (kw_sim_bus_map(&context) != KW_OK)
            kw_sim_violation("bench_dma250: the bus refuses the context memory", node->ctx_base, node->ctx_size);
    } else if (large) {
        dma_bench_fail((uint32_t)node->ctx_base, node->ctx_size);
    }
    dma_bench_caps = (struct dma_bench_caps){
        .nchan = nchan < KW_CFG_DMA_CHANNELS ? nchan : KW_CFG_DMA_CHANNELS, .ring_units = 65280u, .burst_bytes = 0xFFFFu,
        .bursts = (node->flags & DMA250_F_TRIG_BLOCKS) != 0u ? 0xFFu : 0x01u, .max_width = (uint8_t)(1u << bus_log2),
        .mem_chan = MEM_CHAN, .dev_chan = DEV_CHAN, .dev_req = DEV_PRIO, .dev_tx_req = DEV_PRIO, .lost_on_stop = (uint8_t)fifo,
    };
    dma_bench_probe();
}

void dma_bench_run(void)
{
    uint32_t limit = 100000u;                   /* a ring between two memories never ends
                                                 * 두 메모리 사이의 링 전송은 끝나지 않는다. */
    uint64_t before;

    dma250_model_budget(&bench_dma250, ~0u);
    do {
        before = dma250_model_progress(&bench_dma250);
        kw_sim_time_advance(1u);
    } while (dma250_model_progress(&bench_dma250) != before && --limit != 0u);
    if (limit == 0u)
        kw_sim_violation("bench_dma250: the controller does not come to an end", 0u, 0u);
}

void dma_bench_step(uint32_t units)
{
    uint64_t before;

    dma250_model_budget(&bench_dma250, units);
    while (units != 0u) {
        before = dma250_model_progress(&bench_dma250);
        kw_sim_time_advance(1u);
        if (dma250_model_progress(&bench_dma250) == before)
            return;
    }
}

void dma_bench_stuck(int on) { dma250_model_stop_delay(&bench_dma250, on ? ~0u : 1u); }
