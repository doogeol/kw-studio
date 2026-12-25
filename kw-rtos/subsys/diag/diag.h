/* Private to component diag: the start of every part and the handlers of the shell commands. A part supplies its own functions
 * in its own source; what belongs to an option that is 0 is an empty function here. */
#ifndef KW_DIAG_PRIVATE_H
#define KW_DIAG_PRIVATE_H

#include <kw/kw_config.h>
#include <kw/diag.h>

/* ---- start: called once by kw_diag_init(), in this order. Boot, core 0 ----------------------------- */
#if KW_CFG_CRASH_RECORD
/* kw_crash.c: the reset reason, then kw_crash_boot(). */
void kw_diag_crash_init(void);
/* kw_crash.c: abnormal starts in a row before this run, whether it has written a record by now or not. Any context. */
uint32_t kw_diag_crash_starts(void);
#else
static inline void kw_diag_crash_init(void) { }
#endif
#if KW_CFG_RECOVERY
/* kw_recovery.c: the level of this run, from kw_diag_crash_starts(). */
void kw_diag_recovery_init(void);
#else
static inline void kw_diag_recovery_init(void) { }
#endif
#if KW_CFG_LOG_LEVEL > 0
/* kw_log.c: the ring, the start marker with the reset reason, the run-time level. */
void kw_diag_log_init(void);
#else
static inline void kw_diag_log_init(void) { }
#endif
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_LOG_KEEP
/* kw_log.c: writes the ring from the data cache to RAM, for a reset that the firmware does not make itself: kw_arch_reset()
 * does it for the whole cache. Without a lock: any context, fault handlers included. */
void kw_diag_log_sync(void);
#else
static inline void kw_diag_log_sync(void) { }
#endif
#if KW_CFG_DIAG_SHELL
/* kw_diag_shell.c: registers the commands below. */
void kw_diag_shell_init(void);
#else
static inline void kw_diag_shell_init(void) { }
#endif
#if KW_CFG_XFER
/* kw_xfer.c: registers the command xfer. */
void kw_diag_xfer_init(void);
#else
static inline void kw_diag_xfer_init(void) { }
#endif

#if KW_CFG_SUPERVISE
/* kw_sup.c: entry `i` of the table of clients, 0..KW_CFG_SUP_CLIENTS - 1, for the command status: its name, or NULL if the entry
 * is free. *period and *left, in runs of the timer of supervision: its time-out, and what is left of it. Thread. */
const char *kw_diag_sup_client(uint32_t i, uint32_t *period, uint32_t *left);
#endif

/* ---- shell commands: a kw_shell_fn each, in the source of the part. Thread of the shell ------------ */
#if KW_CFG_DIAG_SHELL
#include <kw/kw_shell.h>
/* kw_ident.c: version, one $KV line. */
int kw_diag_cmd_version(kw_shell_t *sh, int argc, char **argv);
/* kw_status.c: status, the $KV, $KS and $KN lines. */
int kw_diag_cmd_status(kw_shell_t *sh, int argc, char **argv);
#if KW_CFG_LOG_LEVEL > 0
/* kw_log.c: log, the records that are still there; log <0..4>, the run-time level. */
int kw_diag_cmd_log(kw_shell_t *sh, int argc, char **argv);
#endif
#if KW_CFG_CRASH_RECORD
/* kw_crash.c: crash, the record as $KC lines, KW_ENOENT without one; crash clear. */
int kw_diag_cmd_crash(kw_shell_t *sh, int argc, char **argv);
#endif
#endif

#endif /* KW_DIAG_PRIVATE_H */
