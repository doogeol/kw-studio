/* Class core "timer". The class has no state of its own: a call is one jump into the driver.
 * "timer" 클래스 코어는 자체 상태가 없다. 호출하면 드라이버로 한 번 분기한다. */
#include <kw/drivers/timer.h>
#include <kw/kw_export.h>

#define COUNTS_MAX 0x7FFFFFFFu          /* the farthest alarm / 가장 먼 알람 */

/* us * f / 10^6 with f = 1000 a + b and us = 1000 c + d is c a + (c b + d a) / 10^3 + d b / 10^6. No product below exceeds
 * 32 bits: b and d are below 1000, a and c below 4,294,968. A 64-bit division would cost 700 to 900 bytes on a Cortex-M0.
 * f = 1000 a + b, us = 1000 c + d이면 us * f / 10^6은 c a + (c b + d a) / 10^3 + d b / 10^6이다. b와 d는 1000 미만, a와 c는
 * 4,294,968 미만이므로 아래 곱셈 결과는 모두 32비트에 들어간다. Cortex-M0에서 64비트 나눗셈은 700~900바이트를 차지한다. */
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
/* A function of its own, so that its export key covers struct kw_timer_ops.
 * 내보내기 키에 struct kw_timer_ops를 포함하려고 별도 함수로 둔다. */
int kw_timer_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(timer_drv, "kw/drivers/timer.h");
KW_EXPORT_RULE(timer_drv, "const " KW_EXPORT_CODES);
KW_EXPORT_ATTR(timer_drv, kw_timer_driver_register, kw_timer_driver_register, "uses=kw_driver,kw_timer_ops");
#endif

#if KW_CFG_MODULES                      /* kw_hwtimer_set_alarm and kw_hwtimer_set_periodic: timer_mod.c
                                         * kw_hwtimer_set_alarm과 kw_hwtimer_set_periodic은 timer_mod.c에 있다. */
KW_EXPORT_HEADER(timer, "kw/drivers/timer.h");
KW_EXPORT_RULE(timer, "const " KW_EXPORT_CODES);
KW_EXPORT(timer, kw_hwtimer_us_to_counts);
KW_EXPORT_THIN(timer, kw_hwtimer_read);
KW_EXPORT_THIN(timer, kw_hwtimer_get_freq);
KW_EXPORT_THIN(timer, kw_hwtimer_cancel_alarm);     /* kw_dev_cb_purge() of the driver core calls it, too
                                                     * 드라이버 코어의 kw_dev_cb_purge()도 호출한다. */
#endif
