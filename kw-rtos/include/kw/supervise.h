/* kw-rtos supervision: threads report within a time limit, and a hardware watchdog is fed only while all of them do
 * (KW_CFG_SUPERVISE). Do not use kw_wdt_service_start() beside it. */
#ifndef KW_SUPERVISE_H
#define KW_SUPERVISE_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_device;

#if KW_CFG_SUPERVISE
/* Starts supervision: a kernel timer every period_ms milliseconds, 1..60000. wdt: the watchdog to start, and to feed while
 * no client is late; NULL: supervision without one. KW_OK; KW_EINVAL: the period, or the time-out of wdt is known and below
 * 3 periods; KW_EBUSY: started already; KW_EPERM: wdt is not NULL and this start is a trial whose watchdog runs
 * (kw_wdt_trial_hold()), confirm first; else the result of kw_wdt_start(). At recovery level KW_RECOVERY_LAST the watchdog is
 * not started; one that runs already is stopped, or fed if it cannot be stopped. The result is KW_OK all the same. A firmware
 * whose loader may have armed the watchdog calls it in main(), between kw_dev_init(0) and kw_kernel_start(): kw_dev_init(1)
 * can last longer than the time-out. Thread or boot; the timer runs once the kernel does. */
int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms);
/* Adds a client that must check in at least every timeout_ms milliseconds, rounded up to periods, 1..255 of them. name: a
 * string that stays valid; it goes into the crash record. A module passes a string that lies in the module, else the purge
 * of its unload does not find the client. Returns the id, 0..KW_CFG_SUP_CLIENTS - 1; KW_EINVAL; KW_ENOSPC. The first check-in
 * is due one time-out from now. Thread, after kw_sup_start(); several threads may register at the same time. */
int kw_sup_register(const char *name, uint32_t timeout_ms);
/* "I am alive": one byte store. id: from kw_sup_register(); a value outside 0..KW_CFG_SUP_CLIENTS - 1, such as an error code
 * that nobody checked, is ignored. An id is dead after kw_sup_unregister(). Any context. */
void kw_sup_checkin(int id);
/* Removes a client, before a long planned pause or the end of a module. KW_OK or KW_EINVAL. Thread. */
int kw_sup_unregister(int id);
/* For the module loader, the first call of every purge pass and once more after the last one: removes the clients whose name
 * lies in [lo, hi). Returns their number, which does not mean that the module was alive. Thread. */
uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi);
/* Weak; called once for the client that is late, after the crash record was written and feeding has stopped. Default without
 * KW_CFG_RECOVERY: nothing, the hardware watchdog resets; with it: kw_recovery_act(KW_CRASH_SUPERVISION). Context of the
 * kernel timer. */
void kw_sup_miss_hook(int id, const char *name);
#else
static inline int kw_sup_start(const struct kw_device *wdt, uint32_t period_ms) { (void)wdt; (void)period_ms; return KW_OK; }
static inline int kw_sup_register(const char *name, uint32_t timeout_ms) { (void)name; (void)timeout_ms; return 0; }
static inline void kw_sup_checkin(int id) { (void)id; }
static inline int kw_sup_unregister(int id) { (void)id; return KW_OK; }
static inline uint32_t kw_sup_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_SUPERVISE_H */
