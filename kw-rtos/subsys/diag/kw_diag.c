/* The start of component diag: see kw/diag.h. */
#include "diag.h"
#include <kw/recovery.h>

#if KW_CFG_LOG_LEVEL > 0 || KW_CFG_CRASH_RECORD || KW_CFG_DIAG_SHELL || KW_CFG_XFER
uint32_t kw_diag_init(void)
{
    kw_diag_crash_init();           /* first: the level follows from the count, and the start marker of the log is the */
    kw_diag_recovery_init();        /* first thing that may name the reset reason */
    kw_diag_log_init();
    kw_diag_shell_init();
    kw_diag_xfer_init();
    return kw_recovery_level();
}
#endif
