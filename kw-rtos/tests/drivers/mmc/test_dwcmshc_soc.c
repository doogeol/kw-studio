/* Driver dwcmshc on the chip of sdhci_soc.overlay.dts, which integrates the controller in another way: what the properties of the
 * node say reaches the hardware, and nothing in the driver or here asks for the chip. On the stand-in of the kernel.
 * 컨트롤러를 다른 방식으로 통합한 sdhci_soc.overlay.dts의 칩에서 dwcmshc 드라이버를 시험한다. 노드 속성값이 하드웨어에
 * 전달되며 드라이버와 이 코드 모두 칩 종류를 묻지 않는다. 커널 대역에서 실행한다. */
#include <stdio.h>
#include <string.h>
#include "kw_stub_kernel.h"
#include "kw_test.h"
#include "sdhci_fixture.h"

int kw_test_checks, kw_test_failures;

void kw_test_fail(const char *file, int line, const char *condition)
{
    kw_test_failures++;
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

/* In place of subsys/emmc.
 * subsys/emmc를 대체한다. */
int kw_emmc_attach(const struct kw_device *dev)
{
    return sdhci_walk(dev, ((struct kw_mmc_host *)dev->data)->f_max, 4, KW_MMC_TIMING_LEGACY);
}
int kw_emmc_detach(const struct kw_device *dev, int park) { (void)dev; (void)park; return KW_OK; }

static void chip(struct kw_sim_model_cfg *c)
{
    c->param[DWCMSHC_P_CAPS] &= ~((uint32_t)SDH_CAP_ADMA2 | KW_BIT(18));
    c->param[DWCMSHC_P_VENDOR] = 0x180;
    c->param[DWCMSHC_P_FLAGS] = DWCMSHC_PF_PIN_OPEN | DWCMSHC_PF_NEED_PLL | DWCMSHC_PF_NO_RST | DWCMSHC_PF_NO_POINTER;
}

static void test_other_chip(void)
{
    static uint8_t out[5u * 512u + 1u], in[5u * 512u + 1u];
    const struct dwcmshc_data *d = HOST->data;

    sdhci_world('B', chip);
    kw_stub_reset();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(HOST));
    CHECK(d->host.caps == KW_MMC_CAP_4BIT && d->host.f_max == 26000000u && d->vendor == 0x180u);
    CHECK(kw_reg_read8(BASE + SDH_PWR) == 0x0Du && kw_reg_read8(BASE + SDH_HC1) == 0xC2u);
    CHECK((dwcmshc_model_get(&hw, 0x1AC, 2) & 1u) != 0u && door_hw_reset(HOST) == KW_ENOTSUP);
    /* The clock controller divides 200 MHz by 8; the divider of the IP stays at 0, PLL Enable is on.
     * 클록 컨트롤러가 200 MHz를 8로 나눈다. IP의 분주기는 0을 유지하고 PLL Enable은 켜져 있다. */
    CHECK(d->host.actual_hz == 25000000u && dwcmshc_model_sd_hz(&hw) == 25000000u && clk_reg_model_get(&clk, 0x04) == 7u);
    CHECK((kw_reg_read16(BASE + SDH_CLK) & 0xFFCFu) == 0x000Fu);
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
    sdhci_fill(out + 1, 5, 8);
    CHECK(sdhci_cmd(HOST, 16, 512, R1) == KW_OK);
    CHECK(sdhci_blocks(HOST, KW_MMC_DATA_WRITE, 5u * 512u, out + 1, 5) == KW_OK);       /* a device with byte addresses
         * 바이트 주소를 쓰는 장치 */
    CHECK(sdhci_blocks(HOST, KW_MMC_DATA_READ, 5u * 512u, in + 1, 5) == KW_OK && sdhci_same(in + 1, 5, 8));
    kw_mmc_host_unlock(HOST);
    CHECK(kw_drv_irq_missed == 0u && sdhci_violations() == 0u && kw_sim_dma_live() == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_other_chip)
KW_TESTS_END

int main(void)
{
    kw_tests[0].fn();
    if (sdhci_violations() != 0u)
        printf("%s: %s / %s\n", kw_tests[0].name, kw_sim_last_violation(), card.what != NULL ? card.what : "");
    printf("1 cores, %d checks, %d failures\n", kw_test_checks, kw_test_failures);
    return kw_test_failures != 0;
}
