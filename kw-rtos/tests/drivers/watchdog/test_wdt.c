/* Host test of class watchdog and driver xwdt on the stand-in of the kernel: one host thread, virtual time. */
#include <stdio.h>
#include <string.h>
#include "kw_stub_kernel.h"
#include "wdt_test.h"
#include <kw/dtcfg/wdmod.h>
#include <kw/dtcfg/xwdt.h>
#include <kw/kw.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* The chip starts and the devices are probed; the caller is a thread. */
static int world(int stoppable, uint32_t boot_ms)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    chip_reset(stoppable, boot_ms);
    devices_reset();
    help_feeds = help_refused = help_sleep = 0;
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(WDT));         /* every watchdog is an early device */
    kw_stub_start();
    return kw_dev_init(1);
}

static void seconds(uint32_t n)
{
    while (n-- != 0u)
        kw_sim_time_advance(1000000);
}

static void test_probe(void)
{
    CHECK(world(1, 0) == 0);
    CHECK(REG(XWDT_LOAD) == 625u && REG(XWDT_CTRL) == 0u && hw.feeds == 0u);
    CHECK(kw_wdt_get_timeout(WDT) == 5000u && kw_wdt_status(WDT) == 0u && kw_wdt_time_left(WDT) == 0u);
    CHECK(clk_reg_model_bit(&clk, GATE) && COUNT_OF_CLOCK == 1u && !kw_wdt_trial_hold());
    seconds(20);
    CHECK(hw.expired == 0u);
}

static void test_timeout(void)
{
    CHECK(world(1, 0) == 0);
    CHECK(kw_wdt_set_timeout(WDT, 1001) == KW_OK && kw_wdt_get_timeout(WDT) == 1008u && REG(XWDT_LOAD) == 126u);
    CHECK(kw_wdt_set_timeout(WDT, 0) == KW_EINVAL && kw_wdt_set_timeout(WDT, 40000) == KW_EINVAL);
    CHECK(kw_wdt_set_timeout(WDT, 32761) == KW_EINVAL && kw_wdt_get_timeout(WDT) == 1008u && hw.feeds == 0u);
    CHECK(kw_wdt_set_timeout(WDT, 32760) == KW_OK && REG(XWDT_LOAD) == 4095u);
    CHECK(kw_wdt_set_timeout(WDT, 1) == KW_OK && kw_wdt_get_timeout(WDT) == 8u);
    CHECK(kw_wdt_set_timeout(WDT, 3000) == KW_OK && kw_wdt_start(WDT) == KW_OK && kw_wdt_time_left(WDT) == 3000u);
    seconds(2);
    CHECK(kw_wdt_time_left(WDT) == 1000u && kw_wdt_set_timeout(WDT, 4000) == KW_OK && kw_wdt_time_left(WDT) == 4000u);
}

static void test_feed(void)
{
    uint32_t i;

    CHECK(world(1, 0) == 0);
    CHECK(kw_wdt_start(WDT) == KW_OK && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
    for (i = 0; i < 5u; i++) {
        seconds(4);
        CHECK(kw_wdt_time_left(WDT) == 1000u && kw_wdt_feed(WDT) == KW_OK && kw_wdt_time_left(WDT) == 5000u);
    }
    seconds(4);
    CHECK(kw_wdt_start(WDT) == KW_OK && kw_wdt_time_left(WDT) == 5000u);        /* it runs: only fed */
    kw_sim_time_advance(4999999);
    CHECK(hw.expired == 0u);
    kw_sim_time_advance(1);
    CHECK(hw.expired == 1u);
    seconds(20);
    CHECK(hw.expired == 1u);
    /* The chip has been reset: the next firmware sees why. */
    xwdt_model_reboot(&hw);
    clk_reg_model_set(&clk, 0x10u, 0u);
    devices_reset();
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0 && kw_wdt_status(WDT) == KW_WDT_ST_RESET_CAUSE);
}

static void test_stop(void)
{
    CHECK(world(1, 0) == 0);
    CHECK(kw_wdt_stop(WDT) == KW_OK && kw_wdt_start(WDT) == KW_OK && kw_wdt_stop(WDT) == KW_OK && kw_wdt_status(WDT) == 0u);
    seconds(10);
    CHECK(hw.expired == 0u && hw.refused == 0u && kw_sim_violations == 0u);
    CHECK(world(0, 0) == 0);
    CHECK(kw_wdt_stop(WDT) == KW_OK && kw_wdt_start(WDT) == KW_OK && kw_sim_violations == 0u);
    CHECK(kw_wdt_stop(WDT) == KW_ENOTSUP && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
    CHECK(hw.refused == 1u && kw_sim_violations == 1u);         /* the attempt */
    kw_sim_violations = 0;
}

static void test_running_at_boot(void)
{
    CHECK(world(0, 2000) == 0);
    CHECK(REG(XWDT_LOAD) == 625u && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING && kw_wdt_time_left(WDT) == 5000u);
    CHECK(hw.feeds == 1u && hw.refused == 0u);
}

static void feed_soon(void *arg) { (void)arg; kw_sim_irq_raise(KW_DT_HELP0_IRQ); }

/* A handler feeds after every register access of a stop: the two writes that stop the watchdog stay together. */
static void test_feed_in_handler(void)
{
    uint32_t n;

    for (n = 1; n < 12u; n++) {
        CHECK(world(1, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
        kw_sim_at_access(n, feed_soon, NULL);
        CHECK(kw_wdt_stop(WDT) == KW_OK && kw_wdt_status(WDT) == 0u);
        CHECK(kw_wdt_get_timeout(WDT) == 5000u && kw_wdt_set_timeout(WDT, 100) == KW_OK && kw_wdt_time_left(WDT) == 0u);
        kw_sim_at_access(1, NULL, NULL);
        CHECK(help_feeds <= 1u && help_refused == 0u && hw.refused == 0u && kw_sim_violations == 0u);
    }
    CHECK(world(1, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
    seconds(4);
    feed_soon(NULL);
    kw_sim_time_advance(1);
    CHECK(help_feeds == 1u && kw_wdt_time_left(WDT) == 5000u);
}

static void test_suspend(void)
{
    uint32_t i;

    CHECK(world(1, 0) == 0);
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && kw_wdt_status(WDT) == 0u);     /* did not run: does not run */
    CHECK(kw_wdt_set_timeout(WDT, 2000) == KW_OK && kw_wdt_start(WDT) == KW_OK);
    for (i = 0; i < 2u; i++) {
        CHECK(kw_pm_suspend() == KW_OK && (REG(XWDT_CTRL) & XWDT_CTRL_EN) == 0u);
        CHECK(!clk_reg_model_bit(&clk, GATE) && COUNT_OF_CLOCK == 0u);
        CHECK(kw_wdt_feed(WDT) == KW_ENODEV && kw_wdt_start(WDT) == KW_ENODEV && kw_wdt_set_timeout(WDT, 9) == KW_ENODEV);
        CHECK(kw_wdt_get_timeout(WDT) == 0u && kw_wdt_time_left(WDT) == 0u && kw_wdt_status(WDT) == 0u);
        seconds(60);
        CHECK(kw_pm_resume() == 0 && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING && kw_wdt_time_left(WDT) == 2000u);
        CHECK(kw_wdt_get_timeout(WDT) == 2000u && COUNT_OF_CLOCK == 1u);
        seconds(1);
        CHECK(kw_wdt_feed(WDT) == KW_OK);
    }
    CHECK(hw.expired == 0u && kw_sim_violations == 0u);
    CHECK(world(0, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(WDT) && COUNT_OF_CLOCK == 1u && kw_wdt_feed(WDT) == KW_OK);
    CHECK(hw.refused == 1u && kw_sim_violations == 1u);
    kw_sim_violations = 0;
}

/* For KW_CFG_WDT_NOWAYOUT = 1. A pointer reaches the real function, the one that a module calls. */
static void test_nowayout(void)
{
    int (*real)(const struct kw_device *dev) = kw_wdt_stop;

    CHECK(world(1, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
    CHECK(kw_wdt_stop(WDT) == KW_EPERM && real(WDT) == KW_EPERM && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
    CHECK(kw_pm_suspend() == KW_OK && (REG(XWDT_CTRL) & XWDT_CTRL_EN) == 0u && kw_pm_resume() == 0);
    CHECK(kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
}

/* The deadline of a trial start: 10 s in the hardware, 5 s in the devicetree. */
static void test_trial(void)
{
    uint64_t before;

    trial = 1;
    boot_info.version = 1;
    boot_info.flags = KW_BOOT_F_WDT;
    CHECK(world(1, 10000) == 0 && kw_wdt_trial_hold() == 1);
    CHECK(REG(XWDT_LOAD) == 1250u && hw.feeds == 0u && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
    CHECK(kw_wdt_get_timeout(WDT) == 5000u);                    /* what the start will put in force */
    before = kw_sim_access_count();
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_sim_access_count() == before && kw_dev_is_ready(WDT));
    seconds(4);
    trial = 0;                                                  /* confirmed: the application feeds from now on */
    CHECK(kw_wdt_trial_hold() == 0 && kw_wdt_start(WDT) == KW_OK && REG(XWDT_LOAD) == 625u && kw_wdt_time_left(WDT) == 5000u);
    trial = 1;
    CHECK(world(1, 10000) == 0);                                /* nobody confirms */
    seconds(9);
    CHECK(hw.expired == 0u);
    seconds(1);
    CHECK(hw.expired == 1u);
    CHECK(world(1, 0) == 0 && REG(XWDT_LOAD) == 625u);          /* the hardware does not run whatever the block says */
    boot_info.flags = 0;
    CHECK(world(1, 10000) == 0 && kw_wdt_trial_hold() == 0 && REG(XWDT_LOAD) == 625u && hw.feeds == 1u);
    boot_info.flags = KW_BOOT_F_WDT;
    trial = 0;
    CHECK(world(1, 10000) == 0 && kw_wdt_trial_hold() == 0 && kw_wdt_time_left(WDT) == 5000u);
    boot_info.version = 0;
    trial = 1;
    CHECK(kw_wdt_trial_hold() == 0);                            /* no block */
    trial = 0;
}

static void test_remove(void)
{
    CHECK(world(1, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
    kw_drv_xwdt.remove(WDT);
    kw_drv_xwdt.remove(WDT);
    CHECK(COUNT_OF_CLOCK == 0u && xwdt_model_left(&hw) == 5000u);       /* nobody stops it by the way */
    /* suspend() has given the clock back already: the enable that is left belongs to somebody else */
    CHECK(world(1, 0) == 0 && kw_drv_xwdt.suspend(WDT) == KW_OK && COUNT_OF_CLOCK == 0u);
    CHECK(kw_clkdev_enable(&kw_dev_clkc, 2) == KW_OK);
    kw_drv_xwdt.remove(WDT);
    CHECK(COUNT_OF_CLOCK == 1u);
}

static void die(void *arg) { hw.f.mode = arg == NULL ? KW_REGFILE_DEAD : KW_REGFILE_FROZEN; }

static void test_dead_hardware(void)
{
    uint32_t n, how, key;

    for (how = 0; how < 2u; how++)
        for (n = 1; n < 30u; n++) {
            CHECK(world(1, 0) == 0);
            kw_sim_at_access(n, die, how == 0u ? NULL : &hw);
            CHECK(kw_wdt_start(WDT) == KW_OK && kw_wdt_feed(WDT) == KW_OK && kw_wdt_set_timeout(WDT, 100) == KW_OK);
            (void)kw_wdt_status(WDT);
            (void)kw_wdt_time_left(WDT);
            if (kw_wdt_stop(WDT) != KW_OK)
                CHECK(kw_wdt_stop(WDT) == KW_ENOTSUP && hw.f.mode != KW_REGFILE_LIVE);
            (void)kw_pm_suspend();
            (void)kw_pm_resume();
            key = kw_spin_lock(&((struct xwdt_data *)WDT->data)->lock);
            kw_spin_unlock(&((struct xwdt_data *)WDT->data)->lock, key);
            CHECK(COUNT_OF_CLOCK == 1u && kw_sim_violations == 0u);
        }
}

static int mod_ok(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int mod_set(const struct kw_device *dev, uint32_t ms) { (void)dev; (void)ms; return KW_OK; }
static const struct kw_watchdog_ops mod_api = { .start = mod_ok, .feed = mod_ok, .set_timeout = mod_set };
static const struct kw_watchdog_ops mod_half_api = { .start = mod_ok, .feed = mod_ok };
static const struct kw_driver mod_drv = { .probe = mod_ok, .api = &mod_api };
static const struct kw_driver mod_half = { .probe = mod_ok, .api = &mod_half_api };

static void test_loadable_driver(void)
{
    const struct kw_device *mod = &kw_dev_mod0;

    CHECK(world(1, 0) == 0);
    CHECK(kw_dev_get(mod) == KW_ENODEV && kw_wdt_start(mod) == KW_ENODEV && kw_wdt_set_timeout(mod, 5) == KW_ENODEV);
    CHECK(kw_watchdog_driver_register(&mod_half, KW_DT_COMPAT_WDMOD) == KW_EINVAL);         /* set_timeout is mandatory */
    CHECK(kw_watchdog_driver_register(&mod_drv, KW_DT_COMPAT_WDMOD) == KW_OK && kw_wdt_feed(mod) == KW_OK);
    CHECK(kw_wdt_stop(mod) == KW_ENOTSUP && kw_wdt_get_timeout(mod) == 0u && kw_wdt_time_left(mod) == 0u && kw_wdt_status(mod) == 0u);
    CHECK(kw_driver_unregister(&mod_drv) == KW_OK && kw_wdt_feed(mod) == KW_ENODEV);
}

int main(void)
{
    /* bit 0: with a watchdog that may be stopped, bit 1: with KW_CFG_WDT_NOWAYOUT */
    static const struct { const char *name; void (*fn)(void); uint32_t builds; } tests[] = {
#define T(fn, builds) { #fn, fn, builds }
        T(test_probe, 3), T(test_timeout, 3), T(test_feed, 3), T(test_stop, 1), T(test_running_at_boot, 3),
        T(test_feed_in_handler, 1), T(test_suspend, 3), T(test_nowayout, 2), T(test_trial, 3), T(test_remove, 3),
        T(test_dead_hardware, 1), T(test_loadable_driver, 1),
    };
    uint32_t i;

    for (i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        if (!(tests[i].builds >> KW_CFG_WDT_NOWAYOUT & 1u))
            continue;
        tests[i].fn();
        if (kw_sim_violations != 0u)
            printf("%s: %s\n", tests[i].name, kw_sim_last_violation());
        CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
