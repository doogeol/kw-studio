/* The host of sdhci.overlay.dts, or of a board derived from it, for the suites of the eMMC subsystem: see mmc_fixture.h. Where the
 * controller is and what it has comes from the configuration of the device, so this file fits every board.
 * eMMC 서브시스템 테스트 모음에서 쓰는 sdhci.overlay.dts 또는 파생 보드의 호스트다. mmc_fixture.h를 참조한다. 컨트롤러의
 * 위치와 구성은 장치 설정에서 가져오므로 모든 보드에 이 파일을 쓴다. */
#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include "dwcmshc_model.h"
#include <kw/dtcfg/dwcmshc.h>
#include "mmc/dwcmshc.h"
#include "mmc/dwcmshc_regs.h"
#include "mmc_fixture.h"
#include "mmc_shell.h"

#ifndef BOARD_SDHCI_SOC
#define BOARD_SDHCI_SOC 0                     /* 1: the chip of sdhci_soc.overlay.dts / 1이면 sdhci_soc.overlay.dts의 칩이다. */
#endif
#define OSC_HZ 200000000u

static struct dwcmshc_model hw;
static struct clk_reg_model clk;
static const struct dwcmshc_cfg *cfg(void) { return HOST->cfg; }

/* The clock controller: the input / (field + 1), one gate for each of the two clocks.
 * 클록 컨트롤러는 입력 / (필드 + 1)로 분주하며 두 클록에 게이트를 하나씩 둔다. */
static uint32_t core_hz(void *arg) { return OSC_HZ / ((clk_reg_model_get(arg, 0x04) & 0x3FFu) + 1u); }
static int clocked(void *arg) { return ((clk_reg_model_get(arg, 0x10) | !mmc_hw_gated()) & 3u) == 3u; }
int mmc_hw_gated(void) { return cfg()->res.clk.dev != NULL; }
static int bus_clock(void) { return !mmc_hw_gated() || (clk_reg_model_get(&clk, 0x10) & 1u) != 0u; }
void mmc_hw_new_clocks(void) { memset(kw_dev_clk0.data, 0, sizeof(struct clk_reg_data)); }

static void init(void *arg)
{
    struct kw_sim_model_cfg c = { .irq = { mmc_host_irq() }, .link = { &mmc_card } };

    (void)arg;
    dwcmshc_model_defaults(&c);
    if (BOARD_SDHCI_SOC) {
        c.param[DWCMSHC_P_CAPS] &= ~((uint32_t)SDH_CAP_ADMA2 | KW_BIT(18));
        c.param[DWCMSHC_P_VENDOR] = 0x180;
        c.param[DWCMSHC_P_FLAGS] = DWCMSHC_PF_PIN_OPEN | DWCMSHC_PF_NEED_PLL | DWCMSHC_PF_NO_RST | DWCMSHC_PF_NO_POINTER;
    }
    dwcmshc_model_init(&hw, mmc_shell_env(), &c);
    hw.core_hz = core_hz;
    hw.clocked = clocked;
    hw.clock_arg = &clk;
}

void mmc_hw_map(void)
{
    static const struct kw_sim_model_cfg none;
    static struct kw_sim_region r[2];

    clk_reg_model_init(&clk, &kw_sim_host_env, &none);
    mmc_shell_clocked(bus_clock);
    mmc_shell_reset_bits(SDH_SWRST, 1, SDH_RST_ALL | SDH_RST_CMD | SDH_RST_DAT);
    init(NULL);
    r[0] = (struct kw_sim_region){ KW_DT_CLK0_REG_BASE, 0x100u, &clk_reg_model_ops, &clk, "clk0" };
    r[1] = mmc_shell(&(struct kw_sim_region){ cfg()->res.base, DWCMSHC_MODEL_SIZE, &dwcmshc_model_ops, &hw, "dwcmshc" });
    if (kw_sim_bus_map(&r[0]) != KW_OK || kw_sim_bus_map(&r[1]) != KW_OK)
        kw_sim_violation("sdhci_suites: cannot map the models", r[1].base, 0);
}

void mmc_hw_power_on(void)
{
    kw_sim_bus_call(init, NULL);
    memset(HOST->data, 0, sizeof(struct dwcmshc_data));
}

void mmc_hw_between(void (*fn)(void)) { (void)fn; }
int  mmc_hw_entry(void (*fn)(void)) { (void)fn; return 0; }
int  mmc_hw_idle(void) { return ((const struct dwcmshc_data *)HOST->data)->req == NULL; }
int  mmc_hw_running(void) { return (clk_reg_model_get(&clk, 0x10) & 3u) != 0u; }
uint32_t mmc_hw_mapped(void) { return (((const struct dwcmshc_data *)HOST->data)->state & DWCMSHC_ST_TABLE) != 0u; }
int  mmc_hw_timing(void) { return 1; }
uint32_t mmc_hw_dma_blocks(void) { return hw.dma_blocks; }
void mmc_hw_stop_dma(void)
{
    if (hw.cstate || hw.dstate)
        mmc_shell_poke(SDH_SWRST, 1, SDH_RST_CMD | SDH_RST_DAT);
}

int mmc_hw_in_data(void) { return hw.dstate != 0u && (hw.mode & SDH_TM_DMA) != 0u; }

void mmc_hw_quiet(int on) { mmc_shell_quiet(on); }
void mmc_hw_dead(int on) { hw.fault.inhibit_stuck = (uint8_t)on; }

uint32_t mmc_hw_hz(uint32_t most)
{
    uint32_t n = (OSC_HZ + 2u * most - 1u) / (2u * most);

    if (cfg()->flags & DWCMSHC_F_CLK_PROVIDER)
        return OSC_HZ / ((OSC_HZ + most - 1u) / most);
    return OSC_HZ / (2u * n);
}
