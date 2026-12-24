/* Class "watchdog" (KW_CLASS_WATCHDOG): watchdogs, which reset the chip when nobody feeds them in time.
 *
 * A watchdog may run before the firmware does, started by the chip or by an earlier stage. Its device is probed early, by
 * kw_dev_init(0): the driver feeds it and sets the time-out of the devicetree (timeout-sec), but neither starts nor stops
 * it. From then on the application feeds: with kw_wdt_feed(), or with the feeder thread kw_wdt_service_start(). While a trial
 * of a new firmware is not confirmed the driver leaves a running watchdog alone, see kw_wdt_trial_hold().
 *
 * Contexts: "thread" with interrupts enabled, "boot" before the calling core schedules, "any" also an interrupt handler and
 * code with interrupts masked. */
#ifndef KW_DRIVERS_WATCHDOG_H
#define KW_DRIVERS_WATCHDOG_H

#include <kw/device.h>
#include <kw/linker.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Operations of a watchdog. The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are
 * appended. */
struct kw_watchdog_ops {
    /* Starts counting with the time-out in force; feeds if it runs already. */
    int      (*start)(const struct kw_device *dev);
    /* Starts the count again. Never blocks: handlers call it. */
    int      (*feed)(const struct kw_device *dev);
    /* Sets the time until the reset, rounded up to what the hardware can do, and feeds if it runs. */
    int      (*set_timeout)(const struct kw_device *dev, uint32_t ms);
    /* Optional. Stops counting; absent for hardware that cannot be stopped. */
    int      (*stop)(const struct kw_device *dev);
    /* Optional. Time-out in force in ms, what set_timeout has really achieved. 0: unknown. */
    uint32_t (*get_timeout)(const struct kw_device *dev);
    /* Optional. Milliseconds until the reset. 0: it does not run. */
    uint32_t (*time_left)(const struct kw_device *dev);
    /* Optional. KW_WDT_ST_* bits. */
    uint32_t (*status)(const struct kw_device *dev);
};
_Static_assert(sizeof(struct kw_watchdog_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/* Bits of kw_wdt_status(). */
#define KW_WDT_ST_RUNNING     0x01u     /* it counts, perhaps since before the firmware */
#define KW_WDT_ST_RESET_CAUSE 0x02u     /* the last reset of the chip came from this watchdog */

/* ---- use -------------------------------------------------------------------------------------------- */
/* `dev`: a device of class watchdog. The user of one that a loadable driver serves calls kw_dev_get() before its first
 * call. */

/* Starts the watchdog with the time-out in force; feeds it if it runs already.
 * KW_OK; KW_ENODEV: the device is not ready. Thread or boot. */
KW_THIN int kw_wdt_start(const struct kw_device *dev);

/* Starts the count again: the next reset is one time-out away. Never blocks.
 * KW_OK; KW_ENODEV: the device is not ready. Any context. */
KW_THIN int kw_wdt_feed(const struct kw_device *dev);

/* Sets the time until the reset to `ms` milliseconds, rounded up to what the hardware can do, and feeds the watchdog if it
 * runs. KW_OK; KW_EINVAL: 0, or more than the hardware can do; KW_ENODEV: the device is not ready. Thread or boot. */
KW_THIN int kw_wdt_set_timeout(const struct kw_device *dev, uint32_t ms);

/* Stops the watchdog. KW_OK, also if it did not run; KW_ENOTSUP: the hardware cannot be stopped; KW_EPERM, always, with
 * KW_CFG_WDT_NOWAYOUT = 1; KW_ENODEV: the device is not ready. Thread or boot. */
KW_THIN int kw_wdt_stop(const struct kw_device *dev);

/* Returns the time-out in force in milliseconds; 0: unknown, or the device is not ready. Any context. */
KW_THIN uint32_t kw_wdt_get_timeout(const struct kw_device *dev);

/* Returns the milliseconds until the reset; 0: it does not run or the hardware does not tell, or the device is not ready.
 * Any context. */
KW_THIN uint32_t kw_wdt_time_left(const struct kw_device *dev);

/* Returns KW_WDT_ST_* bits; 0 also when the hardware does not tell or the device is not ready. Any context. */
KW_THIN uint32_t kw_wdt_status(const struct kw_device *dev);

#ifndef KW_MODULE_BUILD
KW_THIN int kw_wdt_start(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_watchdog_ops)->start(dev);
}
KW_THIN int kw_wdt_feed(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_watchdog_ops)->feed(dev);
}
KW_THIN int kw_wdt_set_timeout(const struct kw_device *dev, uint32_t ms)
{
    return KW_API(dev, struct kw_watchdog_ops)->set_timeout(dev, ms);
}
KW_THIN int kw_wdt_stop(const struct kw_device *dev)
{
#if KW_CFG_WDT_NOWAYOUT                 /* here and so in the real function, too: no module can stop it either */
    (void)dev;
    return KW_EPERM;
#else
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->stop != NULL ? ops->stop(dev) : KW_ENOTSUP;
#endif
}
KW_THIN uint32_t kw_wdt_get_timeout(const struct kw_device *dev)
{
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->get_timeout != NULL ? ops->get_timeout(dev) : 0u;
}
KW_THIN uint32_t kw_wdt_time_left(const struct kw_device *dev)
{
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->time_left != NULL ? ops->time_left(dev) : 0u;
}
KW_THIN uint32_t kw_wdt_status(const struct kw_device *dev)
{
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->status != NULL ? ops->status(dev) : 0u;
}
#endif

/* ---- feeder thread (KW_CFG_WDT_SERVICE) -------------------------------------------------------------- */
/* Creates a thread of priority `prio` that starts the watchdog and feeds it every `period_ms` milliseconds. One per image. A
 * low priority proves that threads of that priority still run. stack, stack_size: memory of the thread, as for
 * kw_thread_create(); it stays in use until kw_wdt_service_stop() has returned. period_ms: at most half the time-out.
 * KW_OK; KW_EBUSY: it runs already; KW_EINVAL: bad period, stack or priority; KW_ENODEV: the device is not ready; KW_EPERM:
 * a trial is not confirmed (kw_wdt_trial_hold()): nothing was started, call it again after kw_update_confirm(). Thread, or
 * boot between kw_dev_init(0) and kw_kernel_start().
 *
 * A firmware that may find a running watchdog (KW_BOOT_F_WDT) calls it at boot, because kw_dev_init(1) can last longer than
 * the time-out: an SPI flash finishes an erase, an eMMC tries again. Those waits sleep, so the feeder runs; the longest
 * stretch in which a probe polls without sleeping is about 1 s. On one core period_ms + 1000 must be below the time-out, or
 * the feeder more urgent than the thread that calls kw_dev_init(1). */
int kw_wdt_service_start(const struct kw_device *dev, uint32_t period_ms, void *stack, uint32_t stack_size, uint8_t prio);

/* Ends the feeder thread and waits for it: on return the stack may be used for something else. The watchdog keeps running;
 * somebody else has to feed it now. KW_OK; KW_EINVAL: there is no feeder, or the feeder itself calls; KW_EISR: the caller may
 * not block: the feeder ends, but the stack is free only after a second call. Thread; blocks for one feed at most. */
int kw_wdt_service_stop(void);

/* Returns 1 while the watchdog that runs is the deadline of a trial start that nobody has confirmed: kw_boot_trial_pending()
 * of kw/boot.h, and KW_BOOT_F_WDT in the information block. A driver then does not touch it in probe() and refuses to
 * suspend, and no feeder starts. Else 0; always 0 with KW_CFG_BOOT = 0. For watchdog drivers and supervision. Any context. */
int kw_wdt_trial_hold(void);

/* ---- drivers in loadable modules ------------------------------------------------------------------ */
#if KW_CFG_DRIVER_MODULES
/* What a loadable watchdog driver calls instead of kw_driver_register(), whose arguments, results and context it has.
 * Thread. */
int kw_watchdog_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_WATCHDOG_H */
