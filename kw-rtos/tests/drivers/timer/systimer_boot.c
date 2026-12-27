/* Boots a kernel test whose time comes from the timer device of systimer.overlay.dts: what the main() of a firmware on such a
 * chip does. The model of the timer follows the virtual time of the bus, which kw_sim_tick() advances.
 * systimer.overlay.dts의 타이머 장치로 시간을 얻는 커널 테스트를 부팅한다. 이런 칩에서 펌웨어의 main()이 하는 일이다. 타이머
 * 모델은 kw_sim_tick()이 진행하는 버스 가상 시간을 따른다. */
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_test.h"
#include "xtimer_model.h"
#include <kw/dtcfg/xtimer.h>
#include <kw/kw_arch.h>

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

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
