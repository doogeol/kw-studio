/* kw-rtos recovery: a table says what follows a fault or a fatal error (KW_CFG_RECOVERY, needs KW_CFG_CRASH_RECORD). The
 * component then defines kw_fault_hook() and kw_fatal_hook(); an application that wants hooks of its own leaves the option 0
 * and may call kw_crash_capture(), kw_crash_set_action() and kw_arch_reset() in them. */
#ifndef KW_RECOVERY_H
#define KW_RECOVERY_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Actions. */
#define KW_RECOVER_HALT   0u        /* the failing core stops with interrupts masked; a hardware watchdog that runs still resets */
#define KW_RECOVER_KILL   1u        /* end the faulting thread. Only for a CPU fault that can be survived, in a thread that holds
                                     * no mutex; for every other cause or state: KW_RECOVER_RESET. What the thread had open
                                     * stays open: the application cleans up, for an update with kw_update_abort(NULL) */
#define KW_RECOVER_UNLOAD 2u        /* KW_RECOVER_KILL, then unload the module, in the system work queue. Only when the thread is
                                     * the module's own and no other unload is pending, else KW_RECOVER_RESET; an unload that
                                     * fails resets. A fault outside a module: as KW_RECOVER_KILL */
#define KW_RECOVER_RESET  3u        /* system reset by kw_arch_reset(); storage is synced first (kw_boot_reset()) only from
                                     * kw_recovery_panic() where kw_drv_can_block() is 1. At level KW_RECOVERY_LAST:
                                     * KW_RECOVER_HALT */
/* Levels of a run. */
#define KW_RECOVERY_NORMAL 0u
#define KW_RECOVERY_SAFE   1u       /* KW_CFG_RECOVERY_SAFE_AFTER abnormal starts in a row: start the least */
#define KW_RECOVERY_LAST   2u       /* KW_CFG_RECOVERY_HALT_AFTER: the next failure halts instead of resetting */

/* One line of the policy: cause KW_CRASH_* (kw/crash.h) and action KW_RECOVER_*. */
struct kw_recovery_rule { uint8_t cause; uint8_t action; };

#if KW_CFG_RECOVERY
/* The policy: the first entry whose cause fits; the entry with cause 0 ends the table and is the default. Weak: an
 * application defines its own. Default: { KW_CRASH_FAULT_MODULE, KW_RECOVER_UNLOAD }, { 0, KW_RECOVER_RESET }. */
extern const struct kw_recovery_rule kw_recovery_rules[];
/* Level of this run, KW_RECOVERY_*, fixed by kw_diag_init(). The application decides what it leaves out. Any context. */
uint32_t kw_recovery_level(void);
/* Applies the policy for a cause that is no CPU fault: KW_RECOVER_KILL and KW_RECOVER_UNLOAD become KW_RECOVER_RESET. Notes
 * the final action in the record of this run. Without one the run is counted as an abnormal start all the same; whoever wants
 * the cause on record calls kw_crash_capture() first, as supervision does. Does not return. Any context, also with the kernel
 * lock held; takes no lock and calls nothing of the kernel. */
void kw_recovery_act(uint32_t cause) __attribute__((noreturn));
/* A failure that the application found itself: a record (KW_CRASH_PANIC, reason, value), then the policy as
 * kw_recovery_act(). A reset from a context that may block goes through kw_boot_reset(), which syncs storage. reason: a short
 * string, 12 characters are kept. Does not return. Any context. */
void kw_recovery_panic(const char *reason, uint32_t value) __attribute__((noreturn));
#else
static inline uint32_t kw_recovery_level(void) { return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_RECOVERY_H */
