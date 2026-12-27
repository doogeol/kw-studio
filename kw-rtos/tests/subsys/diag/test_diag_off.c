/* Every option of component diag is 0: what an application or a driver calls in its normal course still compiles and gives the
 * fixed answers of the headers.
 * diag 구성 요소의 모든 옵션이 0이어도 애플리케이션이나 드라이버가 평소 호출하는 코드는 컴파일되고 헤더에 정해진 값을
 * 반환한다. */
#include <kw/counters.h>
#include <kw/crash.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/log.h>
#include <kw/mline.h>
#include <kw/port.h>
#include <kw/recovery.h>
#include <kw/supervise.h>
#include <kw/xfer.h>
#include "kw_test.h"

KW_PORT_TODO("test.mark");
KW_COUNTER(events);

static int evaluated;
static int touch(void) { return ++evaluated; }

static void test_diag_off(void)
{
    uint32_t size = 5;

    KW_PORT_TODO("test.mark");
    KW_COUNT(events);
    KW_LOG_ERR("%d %u", touch(), size);
    KW_LOG_DBG("no argument");
    CHECK(evaluated == 0);
    CHECK(kw_diag_init() == 0 && kw_recovery_level() == 0 && kw_build_word() == 0);
    CHECK(kw_log_flush() == 0 && kw_log_dump(NULL, NULL) == 0);
    kw_log_kick();
    kw_log_purge_range(0, 100);
    CHECK(kw_crash_get(&size) == NULL && size == 5 && kw_crash_clear() == KW_OK && kw_crash_resets() == 0);
    kw_crash_healthy();
    CHECK(kw_sup_start(NULL, 100) == KW_OK && kw_sup_register("x", 100) == 0 && kw_sup_unregister(0) == KW_OK);
    kw_sup_checkin(0);
    CHECK(kw_sup_purge_range(0, 100) == 0);
}

KW_TESTS_BEGIN
    KW_TEST(test_diag_off)
KW_TESTS_END
