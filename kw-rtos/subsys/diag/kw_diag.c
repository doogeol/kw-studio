/* The start of component diag: see kw/diag.h.
 * diag 구성 요소를 시작한다. kw/diag.h를 참고한다. */
#include "diag.h"
#include <kw/recovery.h>

#if KW_CFG_LOG_LEVEL > 0 || KW_CFG_CRASH_RECORD || KW_CFG_DIAG_SHELL || KW_CFG_XFER
uint32_t kw_diag_init(void)
{
    kw_diag_crash_init();           /* first: the level follows from the count, and the start marker of the log is the
                                     * 횟수에 따라 단계가 정해지므로 먼저 처리한다. 로그의 시작 표식은 */
    kw_diag_recovery_init();        /* first thing that may name the reset reason / 리셋 원인을 처음 표시할 수 있는 곳이다 */
    kw_diag_log_init();
    kw_diag_shell_init();
    kw_diag_xfer_init();
    return kw_recovery_level();
}
#endif
