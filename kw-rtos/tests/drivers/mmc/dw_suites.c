/* The host of dw.overlay.dts, or of a board derived from it, for the suites of the eMMC subsystem: see mmc_fixture.h. Where the
 * controller is and what it has comes from the configuration of the device, so this file fits every board. */
#include "dw_mshc_model.h"
#include <kw/dtcfg/dw_mshc.h>
#include "mmc/dw_mshc.h"
#include "mmc/dw_mshc_regs.h"
#include "mmc_fixture.h"
#include "mmc_shell.h"
#include "mmcclk.h"

#ifndef BOARD_DW_VERID
#define BOARD_DW_VERID 0u                     /* the default of the model */
#endif

static struct dw_mshc_model hw;
static const struct dw_mshc_cfg *cfg(void) { return HOST->cfg; }

static void init(void *arg)
{
    const struct kw_sim_model_cfg c = { .irq = { mmc_host_irq() }, .param = { MMCCLK_CIU_HZ, BOARD_DW_VERID, 0, cfg()->fifo_depth },
                                        .link = { &mmc_card } };

    (void)arg;
    dw_mshc_model_init(&hw, mmc_shell_env(), &c);
    kw_regfile_set(&hw.regs, DW_TMOUT, 0x00000140u);    /* as an earlier stage left it: no data comes in one clock */
}

int mmc_hw_gated(void) { return cfg()->res.clk.dev != NULL; }
static int bus_clock(void) { return !mmc_hw_gated() || mmcclk_on[0] > 0; }
void mmc_hw_new_clocks(void) { mmcclk_reset(); }

void mmc_hw_map(void)
{
    static struct kw_sim_region r;

    mmc_shell_clocked(bus_clock);
    mmc_shell_reset_bits(DW_CTRL, 4, DW_CTRL_RESETS);
    mmc_shell_reset_bits(DW_BMOD, 4, DW_BMOD_SWR);
    init(NULL);
    r = mmc_shell(&(struct kw_sim_region){ cfg()->res.base, 0x1000u, &dw_mshc_model_ops, &hw, "dw_mshc" });
    if (kw_sim_bus_map(&r) != KW_OK)
        kw_sim_violation("dw_suites: cannot map the model", r.base, 0);
}

void mmc_hw_power_on(void)
{
    mmcclk_reset();
    kw_sim_bus_call(init, NULL);
    memset(HOST->data, 0, sizeof(struct dw_mshc_data));
}

void mmc_hw_between(void (*fn)(void)) { (void)fn; }
int  mmc_hw_entry(void (*fn)(void)) { (void)fn; return 0; }
int  mmc_hw_idle(void) { return ((const struct dw_mshc_data *)HOST->data)->req == NULL; }
int  mmc_hw_running(void) { return mmcclk_on[0] != 0 || mmcclk_on[1] != 0; }
uint32_t mmc_hw_mapped(void) { return (((const struct dw_mshc_data *)HOST->data)->state & 2u) >> 1; }  /* DW_ST_MAPPED */

int  mmc_hw_timing(void) { return 0; }
uint32_t mmc_hw_dma_blocks(void) { return hw.dma_blocks; }
void mmc_hw_stop_dma(void)
{
    if (hw.pending || hw.running || hw.data) {
        mmc_shell_poke(DW_CTRL, 4, DW_CTRL_INT_EN | DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET);
        hw.torn = 0;                                    /* BMOD.SWR, which would have to wait for the end of the other resets */
    }
}

int mmc_hw_in_data(void) { return hw.data != 0u && hw.dma; }

void mmc_hw_quiet(int on) { mmc_shell_quiet(on); }
void mmc_hw_dead(int on) { hw.fault.drops = on ? 0xFFFFFFFFu : 0u; }

uint32_t mmc_hw_hz(uint32_t most)
{
    uint32_t n = (MMCCLK_CIU_HZ + 2u * most - 1u) / (2u * most);

    return most >= MMCCLK_CIU_HZ ? MMCCLK_CIU_HZ : MMCCLK_CIU_HZ / (2u * n);
}
