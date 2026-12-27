/* kw/boot_share.h against the byte vectors that the boot contract prints: the block is written by programs that share no
 * code with this one, so only its bytes count.
 * kw/boot_share.h를 부트 규약에 나온 바이트 벡터와 비교한다. 이 블록은 여기와 코드를 공유하지 않는 프로그램이 쓰므로 바이트만
 * 기준으로 삼는다. */
#include <string.h>
#include <kw/crc.h>
#include "kw_test.h"

static uint32_t ram[32];
#define KW_BOOT_SHARE_BASE ram
#define KW_BOOT_NUM_CPUS   4
#include <kw/boot_share.h>
#include "../../subsys/boot/vectors.h"

static int valid(const struct kw_boot_info *i)
{
    return i->version == KW_BOOT_SHARE_VERSION && i->crc == kw_crc32(0, i, offsetof(struct kw_boot_info, crc));
}

static void test_boot_info(void)
{
    const struct kw_boot_info *i = &KW_BOOT_SHARE->info;

    memcpy((uint8_t *)ram + 4, vector_i1, sizeof(vector_i1));
    CHECK(valid(i));
    CHECK(i->rom == 0x4B010001u && i->medium == KW_BOOT_MEDIUM_EMMC_BOOT && i->reset == KW_BOOT_RESET_POWER && i->cores == 2);
    CHECK(i->flags == KW_BOOT_F_CLK && i->clk_hz == 48000000u);
    CHECK(i->bl1_slot == 1 && i->bl1_how == KW_BOOT_HOW_CONFIRMED && i->bl1_version == 3);
    CHECK(i->fw_slot == 3 && i->fw_how == KW_BOOT_HOW_CONFIRMED);
    CHECK(i->reject[0] == 1 && i->reject[1] == 2 && i->reject[2] == 1 && i->reject[3] == 2);
    ((uint8_t *)ram)[0x12] = 4;                             /* one changed byte: as if nobody had written the block
                                                             * 한 바이트만 바뀌어도 아무도 블록을 쓰지 않은 것처럼 처리한다. */
    CHECK(!valid(i));

    memcpy((uint8_t *)ram + 4, vector_i2, sizeof(vector_i2));
    CHECK(valid(i));
    CHECK(i->medium == KW_BOOT_MEDIUM_NOR && i->reset == KW_BOOT_RESET_SOFTWARE && i->flags == (KW_BOOT_F_REQ | KW_BOOT_F_WDT));
    CHECK(i->bl1_slot == 0 && i->bl1_how == KW_BOOT_HOW_NONE && i->fw_slot == 4 && i->fw_how == KW_BOOT_HOW_TRIAL);
}

static void test_boot_request(void)
{
    struct kw_boot_req *r = &KW_BOOT_SHARE->req;

    r->magic = KW_BOOT_REQ_MAGIC;
    r->cmd = KW_BOOT_REQ_TRY_FW(4) | KW_BOOT_REQ_WDT(10);
    r->check = ~r->cmd;
    CHECK(memcmp((uint8_t *)ram + 36, vector_r1, sizeof(vector_r1)) == 0);
    CHECK(KW_BOOT_REQ_TRY_BL1(2) == 2 && KW_BOOT_REQ_TRY_FW(3) == 4);
    CHECK((KW_BOOT_REQ_LOADER_BITS & (KW_BOOT_REQ_NO_MODULES | KW_BOOT_REQ_TRIAL_SENT)) == 0);
}

static void test_boot_gates(void)
{
    uint32_t c;

    for (c = 1; c < KW_BOOT_NUM_CPUS; c++) {
        KW_BOOT_SHARE->gate[c - 1].cmd = KW_BOOT_STOP;
        KW_BOOT_SHARE->gate[c - 1].ack = KW_BOOT_SEEN;
        KW_BOOT_SHARE->gate[c - 1].entry = c;
        CHECK(ram[(48 + 12 * (c - 1)) / 4] == 0x53544F50u && ram[(52 + 12 * (c - 1)) / 4] == 0x5345454Eu &&
              ram[(56 + 12 * (c - 1)) / 4] == c);
    }
    CHECK(KW_BOOT_GO == 0x474F4F4F);
    CHECK(KW_BOOT_SHARE_SIZE == 88 && KW_BOOT_SHARE_SIZE >= sizeof(struct kw_boot_share));     /* 48 + 3 * 12, rounded up to 8
         * 48 + 3 * 12를 8의 배수로 올림한다. */
}

KW_TESTS_BEGIN
    KW_TEST(test_boot_info)
    KW_TEST(test_boot_request)
    KW_TEST(test_boot_gates)
KW_TESTS_END
