/* A timer driver with the mandatory operations only, for test_systimer.c. No hardware behind it.
 * test_systimer.c를 위한 필수 연산만 있는 타이머 드라이버다. 실제 하드웨어는 없다. */
#include <kw/drivers/timer.h>
#include <kw/dtcfg/timplain.h>

static uint32_t tp_read(const struct kw_device *dev) { (void)dev; return 0; }
static uint32_t tp_get_freq(const struct kw_device *dev) { (void)dev; return 1000000u; }
static int tp_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    (void)dev; (void)count; (void)cb; (void)arg;
    return KW_OK;
}
static int tp_ok(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int tp_isr(const struct kw_device *dev) { (void)dev; return 0; }

const struct kw_timer_ops timplain_api = {
    .read = tp_read, .get_freq = tp_get_freq, .set_alarm = tp_set_alarm, .cancel_alarm = tp_ok,
};
const struct kw_driver kw_drv_timplain = { .isr = tp_isr, .probe = tp_ok, .api = &timplain_api };
