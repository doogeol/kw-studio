/* Boots a kernel test whose time comes from the timer device of systimer.overlay.dts: what the main() of a firmware on such a
 * chip does. The model of the timer follows the virtual time of the bus, which kw_sim_tick() advances. */
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_test.h"
#include "xtimer_model.h"
#include <kw/dtcfg/xtimer.h>
#include <kw/kw_arch.h>

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware */

void kw_test_boot(void)
{
    static struct xtimer_model hw;
    static const struct kw_sim_region r = { KW_DT_ST0_REG_BASE, KW_DT_ST0_REG_SIZE, &xtimer_model_ops, &hw, "st0" };
    const struct xtimer_cfg *cfg = kw_dev_st0.cfg;
    struct kw_sim_model_cfg wires = { .irq = { KW_DT_ST0_IRQ }, .param = { 0xFFFFF000u, cfg->res.clk.id } };

    kw_sim_bus_reset();
    xtimer_model_init(&hw, &kw_sim_host_env, &wires);
    CHECK(kw_sim_bus_map(&r) == KW_OK && kw_dev_init(0) == 0);
}
