/* kw/boot.h with KW_CFG_BOOT=0: the questions remain, and their answers are those of a chip without a stage before the
 * firmware. A caller compiles without #if. */
#include "kw_test.h"
#include <kw/boot.h>

static void test_boot_off(void)
{
    CHECK(kw_boot_init() == KW_ENOENT);
    CHECK(kw_boot_info() == NULL);
    CHECK(kw_boot_cores() == KW_CFG_NUM_CORES);             /* every core is in this image already */
    CHECK(!kw_boot_clock_ready());
    CHECK(kw_boot_request_bits() == 0u);
    CHECK(!kw_boot_trial_pending());
}

KW_TESTS_BEGIN
    KW_TEST(test_boot_off)
KW_TESTS_END
