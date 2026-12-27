/* The helper of the watchdog tests: see wdt_test.h.
 * watchdog 테스트용 도우미다. wdt_test.h를 참고한다. */
#include <string.h>
#include "wdt_test.h"
#include <kw/dtcfg/wdhelp.h>
#include <kw/kw.h>

struct clk_reg_model clk;
struct xwdt_model hw;
uint32_t help_sleep, help_feeds, help_refused;
int trial;
struct kw_boot_info boot_info;

const struct kw_boot_info *kw_boot_info(void) { return boot_info.version != 0u ? &boot_info : NULL; }
int kw_boot_trial_pending(void) { return trial; }

void chip_reset(int stoppable, uint32_t boot_ms)
{
    static const struct kw_sim_region r_clk = { KW_DT_CLKC_REG_BASE, KW_DT_CLKC_REG_SIZE, &clk_reg_model_ops, &clk, "clkc" };
    static const struct kw_sim_region r_wdt = { KW_DT_WDT0_REG_BASE, KW_DT_WDT0_REG_SIZE, &xwdt_model_ops, &hw, "wdt0" };
    struct kw_sim_model_cfg cfg = { .param = { (uint32_t)stoppable, boot_ms, GATE }, .link = { &clk } };

    clk_reg_model_init(&clk, &kw_sim_host_env, NULL);
    xwdt_model_init(&hw, &kw_sim_host_env, &cfg);
    (void)kw_sim_bus_map(&r_clk);
    (void)kw_sim_bus_map(&r_wdt);
}

void devices_reset(void)
{
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(kw_dev_clkc.data, 0, sizeof(struct clk_reg_data));
    memset(WDT->data, 0, sizeof(struct xwdt_data));
}

static int help_probe(const struct kw_device *dev)
{
    (void)dev;
    return help_sleep != 0u ? kw_thread_sleep(help_sleep) : KW_OK;
}

static int help_isr(const struct kw_device *dev)
{
    (void)dev;
    help_feeds++;
    help_refused += kw_wdt_feed(WDT) != KW_OK;
    return 1;
}

const struct kw_driver kw_drv_wdhelp = { .isr = help_isr, .probe = help_probe };
