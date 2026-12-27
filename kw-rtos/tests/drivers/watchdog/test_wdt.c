/* Host test of class watchdog and driver xwdt on the stand-in of the kernel: one host thread, virtual time.
 * 커널 대역에서 호스트 스레드 하나와 가상 시간으로 watchdog 클래스와 xwdt 드라이버를 테스트한다. */
#include <stdio.h>
#include <string.h>
#include "kw_stub_kernel.h"
#include "wdt_test.h"
#include <kw/dtcfg/wdmod.h>
#include <kw/dtcfg/xwdt.h>
#include <kw/kw.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* The chip starts and the devices are probed; the caller is a thread.
 * 칩이 시작되고 장치를 probe한다. 호출자는 스레드다. */
static int world(int stoppable, uint32_t boot_ms)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    chip_reset(stoppable, boot_ms);
    devices_reset();
    help_feeds = help_refused = help_sleep = 0;
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(WDT));         /* every watchdog is an early device
                                                                 * 모든 watchdog은 초기 단계에 준비되는 장치다. */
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
    CHECK(kw_wdt_start(WDT) == KW_OK && kw_wdt_time_left(WDT) == 5000u);        /* it runs: only fed
         * 이미 실행 중이어서 갱신만 한다. */
    kw_sim_time_advance(4999999);
    CHECK(hw.expired == 0u);
    kw_sim_time_advance(1);
    CHECK(hw.expired == 1u);
    seconds(20);
    CHECK(hw.expired == 1u);
    /* The chip has been reset: the next firmware sees why.
     * 칩이 리셋되면 다음 펌웨어가 그 이유를 확인한다. */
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
    CHECK(hw.refused == 1u && kw_sim_violations == 1u);         /* the attempt / 시도 횟수 */
    kw_sim_violations = 0;
}

static void test_running_at_boot(void)
{
    CHECK(world(0, 2000) == 0);
    CHECK(REG(XWDT_LOAD) == 625u && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING && kw_wdt_time_left(WDT) == 5000u);
    CHECK(hw.feeds == 1u && hw.refused == 0u);
}

static void feed_soon(void *arg) { (void)arg; kw_sim_irq_raise(KW_DT_HELP0_IRQ); }

/* A handler feeds after every register access of a stop: the two writes that stop the watchdog stay together.
 * 정지 절차에서 레지스터에 접근할 때마다 핸들러가 watchdog을 갱신한다. watchdog을 멈추는 두 쓰기는 연달아 실행돼야 한다. */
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
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && kw_wdt_status(WDT) == 0u);     /* did not run: does not run
         * 실행 중이 아니었고 지금도 실행되지 않는다. */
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

/* For KW_CFG_WDT_NOWAYOUT = 1. A pointer reaches the real function, the one that a module calls.
 * KW_CFG_WDT_NOWAYOUT = 1일 때 사용한다. 포인터로 모듈이 호출하는 실제 함수에 접근한다. */
static void test_nowayout(void)
{
    int (*real)(const struct kw_device *dev) = kw_wdt_stop;

    CHECK(world(1, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
    CHECK(kw_wdt_stop(WDT) == KW_EPERM && real(WDT) == KW_EPERM && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
    CHECK(kw_pm_suspend() == KW_OK && (REG(XWDT_CTRL) & XWDT_CTRL_EN) == 0u && kw_pm_resume() == 0);
    CHECK(kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
}

/* The deadline of a trial start: 10 s in the hardware, 5 s in the devicetree.
 * 시험 부팅 시작 시한은 하드웨어에서 10 s, devicetree에서 5 s다. */
static void test_trial(void)
{
    uint64_t before;

    trial = 1;
    boot_info.version = 1;
    boot_info.flags = KW_BOOT_F_WDT;
    CHECK(world(1, 10000) == 0 && kw_wdt_trial_hold() == 1);
    CHECK(REG(XWDT_LOAD) == 1250u && hw.feeds == 0u && kw_wdt_status(WDT) == KW_WDT_ST_RUNNING);
    CHECK(kw_wdt_get_timeout(WDT) == 5000u);                    /* what the start will put in force / 시작할 때 적용할 값 */
    before = kw_sim_access_count();
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_sim_access_count() == before && kw_dev_is_ready(WDT));
    seconds(4);
    trial = 0;                                                  /* confirmed: the application feeds from now on
                                                                 * 확정했다. 이제 애플리케이션에서 갱신한다. */
    CHECK(kw_wdt_trial_hold() == 0 && kw_wdt_start(WDT) == KW_OK && REG(XWDT_LOAD) == 625u && kw_wdt_time_left(WDT) == 5000u);
    trial = 1;
    CHECK(world(1, 10000) == 0);                                /* nobody confirms / 아무도 확정하지 않는다. */
    seconds(9);
    CHECK(hw.expired == 0u);
    seconds(1);
    CHECK(hw.expired == 1u);
    CHECK(world(1, 0) == 0 && REG(XWDT_LOAD) == 625u);          /* the hardware does not run whatever the block says
                                                                 * 블록에 적힌 내용과 관계없이 하드웨어는 실행되지 않는다. */
    boot_info.flags = 0;
    CHECK(world(1, 10000) == 0 && kw_wdt_trial_hold() == 0 && REG(XWDT_LOAD) == 625u && hw.feeds == 1u);
    boot_info.flags = KW_BOOT_F_WDT;
    trial = 0;
    CHECK(world(1, 10000) == 0 && kw_wdt_trial_hold() == 0 && kw_wdt_time_left(WDT) == 5000u);
    boot_info.version = 0;
    trial = 1;
    CHECK(kw_wdt_trial_hold() == 0);                            /* no block / 블록 없음 */
    trial = 0;
}

static void test_remove(void)
{
    CHECK(world(1, 0) == 0 && kw_wdt_start(WDT) == KW_OK);
    kw_drv_xwdt.remove(WDT);
    kw_drv_xwdt.remove(WDT);
    CHECK(COUNT_OF_CLOCK == 0u && xwdt_model_left(&hw) == 5000u);       /* nobody stops it by the way
         * 도중에 아무도 정지시키지 않는다. */
    /* suspend() has given the clock back already: the enable that is left belongs to somebody else
     * suspend()에서 이미 클록을 반납했다. 남은 활성화 참조는 다른 사용자 것이다. */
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
    CHECK(kw_watchdog_driver_register(&mod_half, KW_DT_COMPAT_WDMOD) == KW_EINVAL);         /* set_timeout is mandatory
         * set_timeout은 필수다. */
    CHECK(kw_watchdog_driver_register(&mod_drv, KW_DT_COMPAT_WDMOD) == KW_OK && kw_wdt_feed(mod) == KW_OK);
    CHECK(kw_wdt_stop(mod) == KW_ENOTSUP && kw_wdt_get_timeout(mod) == 0u && kw_wdt_time_left(mod) == 0u && kw_wdt_status(mod) == 0u);
    CHECK(kw_driver_unregister(&mod_drv) == KW_OK && kw_wdt_feed(mod) == KW_ENODEV);
}

int main(void)
{
    /* bit 0: with a watchdog that may be stopped, bit 1: with KW_CFG_WDT_NOWAYOUT
     * 비트 0은 정지 가능한 watchdog, 비트 1은 KW_CFG_WDT_NOWAYOUT을 쓴 경우다. */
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
