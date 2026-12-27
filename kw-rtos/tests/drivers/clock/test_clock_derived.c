/* Host test: clock tables of a derived chip. clock.overlay.dts with the changes of derived.overlay.dts; the driver is the
 * same. A table that cannot be right fails when the device is probed, and with it every device behind its clocks.
 * 파생 칩의 클록 표를 호스트에서 시험한다. clock.overlay.dts에 derived.overlay.dts의 변경을 적용하고 드라이버는 그대로 쓴다.
 * 잘못된 표는 장치 probe 때 실패하며 그 클록에 연결된 모든 장치도 함께 실패한다. */
#include <stdio.h>
#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include "clkuser.h"
#include "devicetree_generated.h"
#include <kw/drivers/clock.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct clk_reg_model m[4];
static const struct kw_sim_region regions[4] = {
    { KW_DT_CLK0_REG_BASE, KW_DT_CLK0_REG_SIZE, &clk_reg_model_ops, &m[0], "clk0" },
    { KW_DT_CLK1_REG_BASE, KW_DT_CLK1_REG_SIZE, &clk_reg_model_ops, &m[1], "clk1" },
    { KW_DT_CLK2_REG_BASE, KW_DT_CLK2_REG_SIZE, &clk_reg_model_ops, &m[2], "clk2" },
    { KW_DT_CLK3_REG_BASE, KW_DT_CLK3_REG_SIZE, &clk_reg_model_ops, &m[3], "clk3" },
};

int main(void)
{
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    for (i = 0; i < 4u; i++) {
        clk_reg_model_init(&m[i], &kw_sim_host_env, NULL);
        CHECK(kw_sim_bus_map(&regions[i]) == KW_OK);
    }
    clkuser_on = 1;
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 2);                 /* clk0 and clk1; what needs them is not counted
                                                 * clk0과 clk1만 세고 이를 필요로 하는 장치는 세지 않는다. */
    CHECK(kw_dev_state(&kw_dev_clk0) == KW_DEV_FAILED && kw_dev_error(&kw_dev_clk0) == KW_EINVAL);
    CHECK(kw_dev_state(&kw_dev_clk1) == KW_DEV_FAILED && kw_dev_error(&kw_dev_clk1) == KW_EINVAL);
    CHECK(kw_dev_error(&kw_dev_clk2) == KW_ENODEV && kw_dev_error(&kw_dev_user0) == KW_ENODEV);
    CHECK(kw_dev_is_ready(&kw_dev_user1));      /* on a fixed clock / 고정 클록에 연결되어 있다. */
    CHECK(kw_clkdev_enable(&kw_dev_clk0, 1) == KW_ENODEV && kw_clkdev_disable(&kw_dev_clk0, 1) == KW_ENODEV);
    CHECK(kw_clkdev_get_rate(&kw_dev_clk0, 1) == 0u && kw_clkdev_set_rate(&kw_dev_clk0, 0, 1000000u) == KW_ENODEV);
    CHECK(kw_sim_access_count() == 0u);         /* refused before the first access / 첫 접근 전에 거부된다. */

    /* More clocks need no change of the driver: the array of counts follows the largest table of the image.
     * 클록 수가 늘어도 드라이버 변경은 필요 없다. 카운트 배열이 이미지에서 가장 큰 표에 맞춰진다. */
    CHECK(CLK_REG_CLOCKS_MAX == 201u && sizeof(((struct clk_reg_data *)0)->count) == 201u);
    CHECK(kw_dev_is_ready(&kw_dev_clk3) && kw_clkdev_enable(&kw_dev_clk3, 200) == KW_OK);
    CHECK(clk_reg_model_get(&m[3], 0) == 1u && clk_reg_model_get(&m[3], 0xFC) == 0x80000000u);
    CHECK(kw_clkdev_enable(&kw_dev_clk3, 199) == KW_EINVAL && kw_clkdev_disable(&kw_dev_clk3, 200) == KW_OK);
    CHECK(clk_reg_model_get(&m[3], 0) == 0u && clk_reg_model_get(&m[3], 0xFC) == 0u);
    CHECK(kw_sim_violations == 0u);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
