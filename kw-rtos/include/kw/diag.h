/* kw-rtos: the one call that starts log, crash record, recovery and their shell commands. */
#ifndef KW_DIAG_H
#define KW_DIAG_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_LOG_LEVEL > 0 || KW_CFG_CRASH_RECORD || KW_CFG_DIAG_SHELL || KW_CFG_XFER
/* Once, in main(), after kw_kernel_init() and before kw_dev_init(0): brings the count of abnormal starts up to date and fixes
 * the recovery level, prepares the ring of the log with a start marker, sets the run-time level of the log to
 * KW_CFG_LOG_LEVEL and registers the shell commands. Returns kw_recovery_level(), 0 without KW_CFG_RECOVERY. Messages from
 * here on are stored; they are output once the kernel runs, the console is ready and kw_sys_workq_start() has been called,
 * before or after this. Without any of the options it is empty. Boot, core 0. */
uint32_t kw_diag_init(void);
#else
static inline uint32_t kw_diag_init(void) { return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_DIAG_H */
