/* Class "timer" (KW_CLASS_TIMER): hardware timers with one alarm each.
 *
 * A timer is a free-running up-counter modulo 2^32 that runs while its device is ready. The driver of a narrower or a
 * down-counting unit presents this view. The alarm of a device has one user: whoever sets it replaces what was there. The
 * device of /chosen/kw,system-timer belongs to the kernel (kw/systimer.h); others may read it, nothing else.
 *
 * Kernel timers (kw_timer_start() of kw/kw.h) are the first choice: any number of them, in ticks. This class is for what
 * needs a finer step than a tick or an exact interval.
 *
 * Contexts: "thread" with interrupts enabled, "boot" before the calling core schedules, "any" also an interrupt handler,
 * masked interrupts and a held spinlock. */
#ifndef KW_DRIVERS_TIMER_H
#define KW_DRIVERS_TIMER_H

#include <kw/device.h>
#include <kw/linker.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What an alarm calls. Interrupt handler of the timer, no lock held. It may call kw_hwtimer_set_alarm(),
 * kw_hwtimer_set_periodic() and kw_hwtimer_cancel_alarm() for the same device. arg: from the call that set the alarm. */
typedef void (*kw_hwtimer_cb_t)(void *arg);

/* Operations of a timer. The mandatory ones come first: "mandatory-ops": 4 in classes.json. New operations are appended. */
struct kw_timer_ops {
    /* Present count. Takes no lock. */
    uint32_t (*read)(const struct kw_device *dev);
    /* Counts per second behind the prescaler; constant while the device is ready. 0: unknown. */
    uint32_t (*get_freq)(const struct kw_device *dev);
    /* One-shot alarm: cb(arg) once, in the handler, when the counter reaches `count`, never before. A count 0 to 2^31 - 1
     * steps behind the counter has passed: as soon as possible, through the interrupt, never from inside this call. */
    int      (*set_alarm)(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
    /* Ends alarm and periodic mode. On return no callback runs on another core and none comes any more, also if the callback
     * was about to set the next alarm: until then the two calls that set one answer KW_EBUSY. */
    int      (*cancel_alarm)(const struct kw_device *dev);
    /* Optional. cb(arg) every `period` counts, without drift: a handler that comes late does not move the next one, and one
     * that comes later than a whole period is called again at once. */
    int      (*set_periodic)(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
};
_Static_assert(sizeof(struct kw_timer_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/* ---- use -------------------------------------------------------------------------------------------- */
/* `dev`: a device of class timer. The user of a timer that a loadable driver serves calls kw_dev_get() before its first
 * call. A loadable module calls it for every timer whose alarm it sets. */

/* Returns the present count. The device must be ready. Any context, takes no lock. */
KW_THIN uint32_t kw_hwtimer_read(const struct kw_device *dev);

/* Returns the counts per second; constant while the device is ready. 0: unknown, or the device is not ready. Any context. */
KW_THIN uint32_t kw_hwtimer_get_freq(const struct kw_device *dev);

/* Calls cb(arg) once, in the interrupt handler of the timer, when the counter reaches `count`, never before. At most
 * 2^31 - 1 counts ahead: a count that lies 0 to 2^31 - 1 steps behind the counter has passed, and the callback comes as soon
 * as the interrupt can be taken, never from inside this call. Replaces a pending alarm or the periodic mode.
 * KW_OK; KW_EINVAL: cb is NULL; KW_EBUSY: a cancel waits for the callback that is running, nothing is set; KW_ENODEV: the
 * device is not ready; KW_EPERM: the module that contains cb holds no reference on the device (kw_dev_get()). When a module
 * is unloaded its alarm is cancelled. Any context. */
KW_THIN int kw_hwtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);

/* Ends the alarm or the periodic mode. On return the callback does not run on any other core and will not be called again,
 * also if it was about to set the next alarm. Waits for a callback that is running, so its caller must not hold a lock that
 * the callback takes.
 * KW_OK, also when nothing was pending; KW_ENODEV: the device is not ready. Thread, boot, or the alarm callback itself; not
 * another interrupt handler, which could not wait for a callback on another core. */
KW_THIN int kw_hwtimer_cancel_alarm(const struct kw_device *dev);

/* Calls cb(arg) in the interrupt handler every `period` counts, the first time one period from now, without drift. After a
 * handler that came later than a whole period the missed calls follow at once, so their number stays right. The period (2 to
 * 2^31 - 1) must be longer than the handler takes. Replaces a pending alarm.
 * KW_OK; KW_EINVAL: cb is NULL or the period is out of range; KW_ENOTSUP: the timer has no periodic mode; KW_EBUSY,
 * KW_ENODEV, KW_EPERM: as kw_hwtimer_set_alarm(). Any context. */
KW_THIN int kw_hwtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);

#ifndef KW_MODULE_BUILD
KW_THIN uint32_t kw_hwtimer_read(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_timer_ops)->read(dev);
}
KW_THIN uint32_t kw_hwtimer_get_freq(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_timer_ops)->get_freq(dev);
}
KW_THIN int kw_hwtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    return KW_API(dev, struct kw_timer_ops)->set_alarm(dev, count, cb, arg);
}
KW_THIN int kw_hwtimer_cancel_alarm(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_timer_ops)->cancel_alarm(dev);
}
KW_THIN int kw_hwtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);

    return ops->set_periodic != NULL ? ops->set_periodic(dev, period, cb, arg) : KW_ENOTSUP;
}
#endif

/* Converts microseconds to counts of this timer, rounded up; 0x7FFFFFFF if that is less than the result. Exact for every
 * frequency, with 32-bit divisions only. For set-up code: about 1,000 cycles on a Cortex-M0. The device must be ready.
 * Any context. */
uint32_t kw_hwtimer_us_to_counts(const struct kw_device *dev, uint32_t us);

/* ---- drivers in loadable modules ------------------------------------------------------------------ */
#if KW_CFG_DRIVER_MODULES
/* What a loadable timer driver calls instead of kw_driver_register(), whose arguments, results and context it has. Thread. */
int kw_timer_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* What a module gets under the names kw_hwtimer_set_alarm and kw_hwtimer_set_periodic (drivers/timer/timer_mod.c): the same
 * calls, but refused with KW_EPERM unless the module that contains cb holds a reference on the device. The reference is
 * marked, and the unload of the module cancels the alarm. Not for built-in code. Any context. */
int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_TIMER_H */
