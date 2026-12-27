/* KW_CFG_EMMC_BOOT_WP: the device itself keeps both boot areas from being written, from the attach until its power goes. In an area
 * of its own, because the other suites write there.
 * KW_CFG_EMMC_BOOT_WP를 켜면 연결 시점부터 전원이 끊길 때까지 장치 자체가 두 부팅 영역의 쓰기를 막는다. 다른 테스트 모음은
 * 그곳에 쓰므로 별도 영역에서 시험한다. */
#include "mmc_fixture.h"

static void test_protection(void)
{
    struct kw_emmc_info info;

    CHECK(mmc_start('A') == KW_DEV_READY);
    mmc_fill(mmc_buf, 2, 5);
    CHECK(kw_emmc_write(HOST, BOOT1, 5, mmc_buf, 1) == KW_EPERM && kw_emmc_write(HOST, BOOT2, 5, mmc_buf, 2) == KW_EPERM);
    CHECK(kw_emmc_write(HOST, USER, 5, mmc_buf, 2) == KW_OK && kw_emmc_read(HOST, BOOT1, 5, mmc_back, 2) == KW_OK && mmc_sound());
#if KW_CFG_EMMC_ERASE
    CHECK(kw_emmc_erase(HOST, BOOT1, 0, 1, KW_EMMC_ERASE_TRIM) == KW_EPERM);
#endif
    CHECK(mmc_count(6, 0x01AD0100u) == 0u && kw_emmc_restart(HOST) == KW_OK && mmc_count(6, 0x01AD0100u) == 1u);
    /* A device that refuses the bit because it is set already, and one that has lost its power.
     * 이미 설정된 비트라 거부하는 장치와 전원이 끊긴 장치 */
    mmc_card.ext_csd[173] = 1;
    mmc_card.fault.switch_error_index = 173;
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_reattach() == KW_DEV_READY && mmc_sound());
    mmc_card.fault.switch_error_index = 0;
    mmc_power_cycle();
    CHECK(mmc_card.ext_csd[173] == 0u && kw_emmc_restart(HOST) == KW_OK && mmc_card.ext_csd[173] == 1u);
    CHECK(kw_emmc_write(HOST, BOOT1, 5, mmc_buf, 1) == KW_EPERM);
    mmc_forgive();

    mmc_power_on('A');                          /* it does not do it: the board wants to know
                                                 * 장치가 수행하지 않으면 보드가 알아야 한다. */
    mmc_card.ext_csd[173] = 0x40;
    CHECK(mmc_probe() == 1 && kw_dev_error(HOST) == KW_ENOTSUP && mmc_card.commands[0] == 1u);
    mmc_power_on('A');                          /* for good, both areas / 두 영역 모두 영구 보호 */
    mmc_card.ext_csd[173] = 0x44;
    CHECK(mmc_probe() == 0 && kw_dev_is_ready(HOST));
    mmc_power_on('B');                          /* no boot areas / 부팅 영역 없음 */
    CHECK(mmc_probe() == 0 && kw_emmc_get_info(HOST, &info) == KW_OK && info.boot_blocks == 0u && mmc_count(6, 0x01AD0100u) == 0u);
}

MMC_SUITE_BEGIN(emmc_boot_wp)
    KW_TEST(test_protection)
MMC_SUITE_END(emmc_boot_wp)
