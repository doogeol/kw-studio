/* The controllers of spi.overlay.dts on the simulated bus. */
#include <string.h>
#include "kw_sim_bus.h"
#include "spi_world.h"

struct xspi_model spi_hw[4];

#if KW_DT_CLASS_DMA > 0
#include "dma/pl080.h"

#define REQ_LEVELS 8u                       /* request line r of the DMA controller has the levels REQ_LEVELS + 2 r and + 1 */
#define FIRST_LINE 4u                       /* spi_dma.overlay.dts: 4 and 5 of spi0, 6 and 7 of spi1, 8 and 9 of spi3 */

struct pl080_model spi_dma_hw;
uint32_t spi_world_count[SPI_DMA_ACCESSES];
uint64_t spi_world_repair_at;
static uint32_t fail_at[SPI_DMA_ACCESSES];
static struct kw_sim_env dma_env;

void spi_world_fail(enum spi_world_access kind, uint32_t n)
{
    memset(fail_at, 0, sizeof fail_at);
    fail_at[kind] = n;
}
static int fails(enum spi_world_access kind)
{
    spi_world_count[kind]++;
    return fail_at[kind] != 0u && --fail_at[kind] == 0u;
}
/* The model reaches the data register as a bus master and memory by the other two calls. */
static int master_read(void *host, uint32_t addr, uint32_t width, uint32_t *value)
{
    *value = 0u;
    return fails(SPI_DMA_RX_REG) ? -1 : kw_sim_host_env.master_read(host, addr, width, value);
}
static int master_write(void *host, uint32_t addr, uint32_t width, uint32_t value)
{
    return fails(SPI_DMA_TX_REG) ? -1 : kw_sim_host_env.master_write(host, addr, width, value);
}
static int mem_read(void *host, uint32_t addr, void *buf, uint32_t len)
{
    return fails(SPI_DMA_TX_MEM) ? -1 : kw_sim_host_env.mem_read(host, addr, buf, len);
}
static int mem_write(void *host, uint32_t addr, const void *buf, uint32_t len)
{
    return fails(SPI_DMA_RX_MEM) ? -1 : kw_sim_host_env.mem_write(host, addr, buf, len);
}

/* A step of time for both sides of the request lines, in turns: a byte is on its way in while the one before is stored. One
 * after the other, each side would see the other stand still for the whole step. */
static void tick(void *model)
{
    uint32_t limit = 200000u, before, i;

    if (kw_sim_host_env.now_us(kw_sim_host_env.host) >= spi_world_repair_at) {
        spi_hw[0].stop_after[0] = spi_hw[0].stop_after[1] = ~0u;
        spi_hw[0].hold[0] = spi_hw[0].hold[1] = 0u;
    }
    do {
        before = pl080_model_get(model, PL080_COUNT_PROGRESS) + spi_hw[0].bytes + spi_hw[1].bytes + spi_hw[3].bytes;
        for (i = 0; i < 4u; i++)
            xspi_model_ops.tick(&spi_hw[i]);
        pl080_model_ops.tick(model);
    } while (pl080_model_get(model, PL080_COUNT_PROGRESS) + spi_hw[0].bytes + spi_hw[1].bytes + spi_hw[3].bytes != before && --limit != 0u);
    if (limit == 0u)
        kw_sim_host_env.violation(kw_sim_host_env.host, "spi_world: the DMA controller does not come to an end", 0u, 0u);
}

void spi_world_unclaim(void) { memset(kw_dev_dma0.data, 0, sizeof(struct pl080_data)); }

static void map_dma(void)
{
    static struct kw_sim_model_ops ops;
    static struct kw_sim_region r;
    const struct kw_sim_model_cfg cfg = { .irq = { KW_DT_DMA0_IRQ }, .param = { 0x80u, REQ_LEVELS } };

    ops = (struct kw_sim_model_ops){ pl080_model_ops.read, pl080_model_ops.write, tick };
    dma_env = kw_sim_host_env;
    dma_env.master_read = master_read;
    dma_env.master_write = master_write;
    dma_env.mem_read = mem_read;
    dma_env.mem_write = mem_write;
    memset(fail_at, 0, sizeof fail_at);
    memset(spi_world_count, 0, sizeof spi_world_count);
    spi_world_repair_at = ~(uint64_t)0;
    spi_world_unclaim();
    memset(kw_dev_dma0.state, 0, sizeof *kw_dev_dma0.state);
    pl080_model_init(&spi_dma_hw, &dma_env, &cfg);
    r = (struct kw_sim_region){ KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE, &ops, &spi_dma_hw, "dma0" };
    if (kw_sim_bus_map(&r) != KW_OK)
        kw_sim_violation("spi_world: cannot map the DMA controller", r.base, 0);
}
#endif

void spi_world_map(const struct kw_sim_env *env)
{
    static const uintptr_t base[4] = { KW_DT_SPI0_REG_BASE, KW_DT_SPI1_REG_BASE, KW_DT_SPI2_REG_BASE, KW_DT_SPI3_REG_BASE };
    static const char *const name[4] = { "spi0", "spi1", "spi2", "spi3" };
    static const struct kw_sim_model_ops *ops = &xspi_model_ops;
    static struct kw_sim_region r[4];
    uint32_t i;

#if KW_DT_CLASS_DMA > 0
    static struct kw_sim_model_ops no_tick;             /* the DMA controller gives them their time */

    no_tick = (struct kw_sim_model_ops){ xspi_model_ops.read, xspi_model_ops.write, NULL };
    ops = &no_tick;
    map_dma();
#endif
    for (i = 0; i < 4u; i++) {
        struct kw_sim_model_cfg cfg = { .param = { SPI_WORLD_HZ, i == 0u ? SPI_WORLD_LINES : i == 1u ? 1u : 4u,
                                                   i == 0u ? SPI_WORLD_DEPTH : 0u, i == 0u && SPI_WORLD_DEPTH != 16u } };

#if KW_DT_CLASS_DMA > 0
        if (i != 2u) {
            uint32_t line = FIRST_LINE + 2u * (i == 3u ? 2u : i);

            cfg.param[4] = REQ_LEVELS + 2u * line + 1u;             /* + 1: the parameter 0 means "not wired" */
            cfg.param[5] = REQ_LEVELS + 2u * (line + 1u) + 1u;
        }
#endif
        xspi_model_init(&spi_hw[i], env, &cfg);
        r[i] = (struct kw_sim_region){ base[i], XSPI_MODEL_SIZE, ops, &spi_hw[i], name[i] };
        if (kw_sim_bus_map(&r[i]) != KW_OK)
            kw_sim_violation("spi_world: cannot map a model", base[i], i);
    }
}
