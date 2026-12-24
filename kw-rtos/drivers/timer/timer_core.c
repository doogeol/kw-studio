/* Class core "timer". The class has no state of its own: a call is one jump into the driver. */
#include <kw/drivers/timer.h>
#include <kw/kw_export.h>

#define COUNTS_MAX 0x7FFFFFFFu          /* the farthest alarm */

/* us * f / 10^6 with f = 1000 a + b and us = 1000 c + d is c a + (c b + d a) / 10^3 + d b / 10^6. No product below exceeds
 * 32 bits: b and d are below 1000, a and c below 4,294,968. A 64-bit division would cost 700 to 900 bytes on a Cortex-M0. */
uint32_t kw_hwtimer_us_to_counts(const struct kw_device *dev, uint32_t us)
{
    uint32_t f = kw_hwtimer_get_freq(dev);
    uint32_t a = f / 1000u, b = f % 1000u, c = us / 1000u, d = us % 1000u;
    uint32_t t1 = c * b, t2 = d * a, n;

    if (a != 0u && c > COUNTS_MAX / a)
        return COUNTS_MAX;
    n = c * a + t1 / 1000u + t2 / 1000u + ((t1 % 1000u + t2 % 1000u) * 1000u + d * b + 999999u) / 1000000u;
    return n > COUNTS_MAX ? COUNTS_MAX : n;
}

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_timer_ops. */
int kw_timer_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(timer_drv, "kw/drivers/timer.h");
KW_EXPORT_RULE(timer_drv, "const " KW_EXPORT_CODES);
KW_EXPORT_ATTR(timer_drv, kw_timer_driver_register, kw_timer_driver_register, "uses=kw_driver,kw_timer_ops");
#endif

#if KW_CFG_MODULES                      /* kw_hwtimer_set_alarm and kw_hwtimer_set_periodic: timer_mod.c */
KW_EXPORT_HEADER(timer, "kw/drivers/timer.h");
KW_EXPORT_RULE(timer, "const " KW_EXPORT_CODES);
KW_EXPORT(timer, kw_hwtimer_us_to_counts);
KW_EXPORT_THIN(timer, kw_hwtimer_read);
KW_EXPORT_THIN(timer, kw_hwtimer_get_freq);
KW_EXPORT_THIN(timer, kw_hwtimer_cancel_alarm);     /* kw_dev_cb_purge() of the driver core calls it, too */
#endif
