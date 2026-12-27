/* eMMC subsystem on the board as its devicetree describes it: the best modes that board and device have in common, all sizes of
 * requests, one fault, suspend and hand-over. Short, and right for every board: a derived one says with DEFINES what it is.
 * 보드의 devicetree에 기술된 대로 eMMC 서브시스템을 시험한다. 보드와 장치가 함께 지원하는 최상의 모드, 모든 요청 크기, 오류
 * 하나, 중단과 인계를 확인한다. 짧고 모든 보드에 맞는다. 파생 보드는 DEFINES로 구성을 알린다. */
#include <kw/storage.h>
#include "mmc_door.h"
#include "mmc_fixture.h"

#ifndef BOARD_PART
#define BOARD_PART  'A'                 /* the device, see emmc_card_fixture() / 장치는 emmc_card_fixture()를 참조한다. */
#define BOARD_WIDTH 8u
#define BOARD_HS    1u
#define BOARD_HZ    52000000u           /* the clock that both allow / 양쪽이 허용하는 클록 */
#define BOARD_RST   1u                  /* the board has the reset pin, and the controller drives it
                                         * 보드에 리셋 핀이 있고 컨트롤러가 구동한다. */
#endif

static void test_board(void)
{
    static const uint16_t sizes[] = { 1, 2, 8, 63, 64, 65, 255, 256, 257 };
    const struct kw_partition *fs = kw_part_find(8);
    struct kw_emmc_info n;
    uint32_t i, at = 5000;

    CHECK(mmc_start(BOARD_PART) == KW_DEV_READY && mmc_sound());
    CHECK(kw_emmc_get_info(HOST, &n) == KW_OK && n.bus_width == BOARD_WIDTH && n.timing == BOARD_HS && n.clock_hz == mmc_hw_hz(BOARD_HZ));
    CHECK(mmc_card.hz == n.clock_hz && mmc_card.width == BOARD_WIDTH && mmc_card.hs == BOARD_HS);
    CHECK(kw_mmc_host_lock(HOST) == KW_OK);
    CHECK(door_hw_reset(HOST) == (BOARD_RST ? KW_OK : KW_ENOTSUP));   /* RST_n_FUNCTION is 0: the device ignores the pulse
         * RST_n_FUNCTION이 0이라 장치가 펄스를 무시한다. */
    kw_mmc_host_unlock(HOST);
    CHECK(mmc_count(EMMC_EV_RST_N, 0) == BOARD_RST);
    CHECK(kw_emmc_restart(HOST) == KW_OK && mmc_sound());               /* a pulse behind the back of the subsystem: from CMD0 again
         * 서브시스템 모르게 펄스가 발생해 CMD0부터 다시 시작한다. */
    for (i = 0; i < 2u * sizeof sizes / sizeof sizes[0]; i++) {         /* aligned, and at an odd address
         * 정렬된 주소와 홀수 주소 */
        uint32_t blocks = sizes[i / 2u], odd = i & 1u;

        mmc_fill(mmc_buf + odd, blocks, i);
        CHECK(kw_emmc_write(HOST, USER, at, mmc_buf + odd, blocks) == KW_OK && mmc_holds(USER, at, blocks, i));
        memset(mmc_back, 0x5A, blocks * 512u + 8u);
        CHECK(kw_emmc_read(HOST, USER, at, mmc_back + 4u - odd, blocks) == KW_OK && mmc_same(mmc_back + 4u - odd, blocks, i));
        CHECK(mmc_back[3u - odd] == 0x5Au && mmc_back[blocks * 512u + 4u - odd] == 0x5Au);
        at += blocks;
    }
    CHECK((mmc_hw_dma_blocks() != 0u) == (KW_CFG_MMC_DMA != 0));
    mmc_fill(mmc_buf, 8, 77);
    mmc_card.fault.wr_crc_block = 3;
    CHECK(kw_part_write(fs, 16, mmc_buf, 8) == KW_OK);
    mmc_card.fault.rd_crc_block = 5;
    CHECK(kw_part_read(fs, 16, mmc_back, 8) == KW_OK && mmc_same(mmc_back, 8, 77) && mmc_card.fault.rd_crc_block == -1 && mmc_sound());
    CHECK(kw_pm_suspend() == KW_OK && mmc_card.hz == 0u && !mmc_hw_running() && kw_pm_resume() == 0 && mmc_sound());
    CHECK(kw_part_read(fs, 16, mmc_back, 8) == KW_OK && mmc_same(mmc_back, 8, 77));
    CHECK(kw_storage_sync_all() == KW_OK && kw_part_read(fs, 16, mmc_back, 8) == KW_ENODEV);
    CHECK(kw_emmc_restart(HOST) == KW_OK && kw_part_read(fs, 16, mmc_back, 8) == KW_OK && mmc_same(mmc_back, 8, 77) && mmc_sound());
}

MMC_SUITE_BEGIN(emmc_board)
    KW_TEST(test_board)
MMC_SUITE_END(emmc_board)
