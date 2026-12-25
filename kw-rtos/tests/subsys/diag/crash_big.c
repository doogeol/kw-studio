/* The crash record of another image of the chip, one with KW_CFG_CRASH_SIZE = 512 (CMakeLists.txt): the same source under
 * other names. */
#define kw_crash_get           big_crash_get
#define kw_crash_clear         big_crash_clear
#define kw_crash_capture_fault big_crash_capture_fault
#define kw_crash_capture       big_crash_capture
#define kw_crash_set_action    big_crash_set_action
#define kw_crash_boot          big_crash_boot
#define kw_crash_resets        big_crash_resets
#define kw_crash_sync          big_crash_sync
#define kw_crash_healthy       big_crash_healthy
#define kw_diag_crash_init     big_diag_crash_init
#define kw_diag_crash_starts   big_diag_crash_starts
#define kw_diag_cmd_crash      big_diag_cmd_crash
#include "../../../subsys/diag/kw_crash.c"
