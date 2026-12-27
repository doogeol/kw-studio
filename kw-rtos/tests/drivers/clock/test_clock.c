/* Host test of class clock and driver clk_reg on the stand-in of the kernel: one host thread, so that the hardware fails and
 * the interrupts come at exact places. Also what a device answers that waits for a loadable driver.
 * 커널 대역에서 clock 클래스와 clk_reg 드라이버를 호스트 테스트한다. 호스트 스레드 하나만 써서 하드웨어 오류와 인터럽트가
 * 정확한 위치에서 발생하게 한다. 로드 가능한 드라이버를 기다리는 장치의 응답도 확인한다. */
#include <string.h>
#include "clock_cases.h"
#include <kw/dtcfg/clkmod.h>
#include "kw_stub_kernel.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

void platform_reset(void)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    regions_mapped = 0;
}

void platform_start(void) { kw_stub_start(); }

/* ---- a loadable driver: one clock whose rate cannot be set ---------------------------------------------
 * 속도를 설정할 수 없는 클록 하나를 가진 로드 가능 드라이버 */
static int mod_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int mod_enable(const struct kw_device *dev, uint32_t id) { (void)dev; return id == 0u ? KW_OK : KW_EINVAL; }
static uint32_t mod_get_rate(const struct kw_device *dev, uint32_t id) { (void)dev; return id == 0u ? 1234u : 0u; }
static const struct kw_clock_ops mod_api = { .enable = mod_enable, .disable = mod_enable, .get_rate = mod_get_rate };
static const struct kw_clock_ops mod_half_api = { .enable = mod_enable, .disable = mod_enable };
static const struct kw_driver mod_drv = { .probe = mod_probe, .api = &mod_api };
static const struct kw_driver mod_half = { .probe = mod_probe, .api = &mod_half_api };

static void test_loadable_driver(void)
{
    const struct kw_clk_ref clk = { &kw_dev_mod0, 0 };

    CHECK(world_reset(0) == 0);
    CHECK(kw_dev_get(&kw_dev_mod0) == KW_ENODEV && kw_clk_enable(&clk) == KW_ENODEV && kw_clk_disable(&clk) == KW_ENODEV);
    CHECK(kw_clk_set_rate(&clk, 1) == KW_ENODEV && (int)kw_clk_get_rate(&clk) == KW_ENODEV);
    CHECK(kw_clock_driver_register(&mod_half, KW_DT_COMPAT_CLKMOD) == KW_EINVAL);           /* get_rate is mandatory
         * get_rate는 필수다. */
    CHECK(kw_clock_driver_register(&mod_drv, KW_DT_COMPAT_CLKMOD) == KW_OK);
    CHECK(kw_clk_enable(&clk) == KW_OK && kw_clk_get_rate(&clk) == 1234u && kw_clk_set_rate(&clk, 1234u) == KW_ENOTSUP);
    CHECK(kw_driver_unregister(&mod_drv) == KW_OK && kw_clk_enable(&clk) == KW_ENODEV && kw_sim_violations == 0u);
}

KW_TESTS_BEGIN
    CLOCK_CASES
    KW_TEST(test_loadable_driver)
KW_TESTS_END

int main(void)
{
    unsigned i;

    for (i = 0; i < kw_ntests; i++) {
        kw_tests[i].fn();
        if (kw_sim_violations != 0u)
            printf("%s: %s\n", kw_tests[i].name, kw_sim_last_violation());
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}
