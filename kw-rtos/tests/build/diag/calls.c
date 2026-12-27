/* Every macro and every function of the headers of component diag that exists whatever the options are, as firmware uses them.
 * diag 헤더에서 옵션과 관계없이 항상 제공하는 모든 매크로와 함수를 펌웨어와 같은 방식으로 쓴다. */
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

KW_PORT_TODO("test.file");
KW_COUNTER(first_count);
KW_COUNTER(second_count);

uint32_t diag_calls(uint32_t u, int32_t i, uint8_t b, const void *p, int id);
uint32_t diag_calls(uint32_t u, int32_t i, uint8_t b, const void *p, int id)
{
    uint32_t size = 0;

    KW_PORT_TODO("test.function");
    KW_COUNT(first_count);
    KW_COUNT(second_count);
    KW_LOG_ERR("no argument");
    KW_LOG_WRN("%u %d %x %p", u, i, b, p);
    KW_LOG_INF("%u %u %u %u %u %u %u", u, u, u, u, u, u, u);
    KW_LOG_DBG("%s %c %%", "text", b);
    if (u != 0u)
        KW_LOG_ERR("%i", i);
    else
        KW_LOG_ERR("%X", u);
    kw_sup_checkin(id);
    kw_crash_healthy();
    if (kw_crash_get(&size) != NULL)
        size += (uint32_t)kw_crash_clear();
    size += kw_log_flush() + kw_log_dump(NULL, NULL) + kw_crash_resets() + kw_recovery_level() + kw_build_word();
    size += (uint32_t)(kw_sup_start(NULL, 100) + kw_sup_register("client", 1000) + kw_sup_unregister(id));
    return size + kw_diag_init();
}
