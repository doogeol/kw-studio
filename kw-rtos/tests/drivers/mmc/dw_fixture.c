/* See dw_fixture.h.
 * dw_fixture.h 참조 */
#include "devicetree_generated.h"
#include "dw_fixture.h"
#include "kw_sim_bus.h"
#include <kw/kw_err.h>
#include "mmcclk.h"

struct dw_mshc_model dw_hw;
struct emmc_card dw_card;

void dw_fixture_map(char part, uint32_t fifo_depth)
{
    static uint8_t pool[DW_POOL_CHUNKS * EMMC_CHUNK_BYTES];
    static struct kw_sim_region r;
    const struct kw_sim_model_cfg cfg = { .irq = { KW_DT_EMMC_IRQ }, .param = { MMCCLK_CIU_HZ, 0, 0, fifo_depth }, .link = { &dw_card } };

    mmcclk_reset();
    emmc_card_fixture(&dw_card, part, pool, DW_POOL_CHUNKS);
    dw_card.env = &kw_sim_host_env;
    dw_mshc_model_init(&dw_hw, &kw_sim_host_env, &cfg);
    kw_regfile_set(&dw_hw.regs, 0x14u, 0x00000140u);    /* TMOUT as an earlier stage left it: no data comes in one clock
                                                         * 앞 단계에서 남긴 TMOUT 값이다. 클록 한 번에는 데이터가 오지 않는다. */
    r = (struct kw_sim_region){ KW_DT_EMMC_REG_BASE, 0x1000u, &dw_mshc_model_ops, &dw_hw, "dw_mshc" };
    if (kw_sim_bus_map(&r) != KW_OK)
        kw_sim_violation("dw_fixture: cannot map the model", r.base, 0);
}
