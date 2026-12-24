/* Class "timer": the calls that set an alarm, as loadable modules get them.
 *
 * The driver keeps the callback, so nobody else knows that a module has one. Therefore the module must hold a reference on
 * the device, and the hold is marked before the alarm is set: when the module goes, kw_dev_cb_purge() cancels the alarm of
 * every device that it finds marked. The address of the callback names the module. A return address would not: a call that
 * is the last statement of a function returns to the caller of that function. */
#include <kw/drivers/timer.h>
#include <kw/kw_export.h>
#include "core/kw_core.h"

#if KW_CFG_MODULES
int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    if (cb == NULL)
        return KW_EINVAL;
    if (kw_dev_hold_mark(dev, (const void *)(uintptr_t)cb) != KW_OK)
        return KW_EPERM;
    return KW_API(dev, struct kw_timer_ops)->set_alarm(dev, count, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_alarm, kw_timer_mod_set_alarm);

int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);

    if (cb == NULL)
        return KW_EINVAL;
    if (ops->set_periodic == NULL)
        return KW_ENOTSUP;
    if (kw_dev_hold_mark(dev, (const void *)(uintptr_t)cb) != KW_OK)
        return KW_EPERM;
    return ops->set_periodic(dev, period, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_periodic, kw_timer_mod_set_periodic);
#endif
