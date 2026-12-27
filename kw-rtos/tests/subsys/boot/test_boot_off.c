/* kw/boot.h with KW_CFG_BOOT=0: the questions remain, and their answers are those of a chip without a stage before the
 * firmware. A caller compiles without #if.
 * KW_CFG_BOOT=0일 때도 kw/boot.h의 조회 함수는 남는다. 결과는 펌웨어 앞 단계가 없는 칩과 같다. 호출 코드는 #if 없이
 * 컴파일된다. */
#include "kw_test.h"
#include <kw/boot.h>

static void test_boot_off(void)
{
    CHECK(kw_boot_init() == KW_ENOENT);
    CHECK(kw_boot_info() == NULL);
    CHECK(kw_boot_cores() == KW_CFG_NUM_CORES);             /* every core is in this image already
                                                             * 모든 코어가 이미 이 이미지에 포함되어 있다 */
    CHECK(!kw_boot_clock_ready());
    CHECK(kw_boot_request_bits() == 0u);
    CHECK(!kw_boot_trial_pending());
}

KW_TESTS_BEGIN
    KW_TEST(test_boot_off)
KW_TESTS_END
