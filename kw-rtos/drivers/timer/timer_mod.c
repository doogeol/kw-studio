/* Class "timer": the calls that set an alarm, as loadable modules get them.
 *
 * The driver keeps the callback, so nobody else knows that a module has one. Therefore the module must hold a reference on
 * the device, and the hold is marked before the alarm is set: when the module goes, kw_dev_cb_purge() cancels the alarm of
 * every device that it finds marked. The address of the callback names the module. A return address would not: a call that
 * is the last statement of a function returns to the caller of that function.
 *
 * An unload that runs on another core may take the mark back and cancel between the mark and the alarm, and would find
 * nothing after that. So the mark is set again behind the alarm: the next pass of the unload finds it. Interrupts are masked
 * from the first mark to the second, because the unload can end a thread only where it can be interrupted. */
#include <kw/drivers/timer.h>
#include <kw/kw_export.h>
#include "core/kw_core.h"

#if KW_CFG_MODULES
/* set: the operation of the driver, n: its count or its period. */
static int set_marked(const struct kw_device *dev, int (*set)(const struct kw_device *, uint32_t, kw_hwtimer_cb_t, void *),
                      uint32_t n, kw_hwtimer_cb_t cb, void *arg)
{
    const void *in_module = (const void *)(uintptr_t)cb;
    uint32_t key = kw_irq_lock();
    int r = KW_EPERM;

    if (kw_dev_hold_mark(dev, in_module) == KW_OK) {
        r = set(dev, n, cb, arg);
        if (r == KW_OK && kw_dev_hold_mark(dev, in_module) != KW_OK) {      /* the hold has gone: nobody would cancel it */
            (void)KW_API(dev, struct kw_timer_ops)->cancel_alarm(dev);
            r = KW_EPERM;
        }
    }
    kw_irq_unlock(key);
    return r;
}

int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    if (cb == NULL)
        return KW_EINVAL;
    return set_marked(dev, KW_API(dev, struct kw_timer_ops)->set_alarm, count, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_alarm, kw_timer_mod_set_alarm);

int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);

    if (cb == NULL)
        return KW_EINVAL;
    if (ops->set_periodic == NULL)
        return KW_ENOTSUP;
    return set_marked(dev, ops->set_periodic, period, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_periodic, kw_timer_mod_set_periodic);
#endif
