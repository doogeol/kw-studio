/* Class "timer": the calls that set an alarm, as loadable modules get them.
 *
 * The driver keeps the callback, so nobody else knows that a module has one. Therefore the module must hold a reference on
 * the device, and the hold is marked before the alarm is set: when the module goes, kw_dev_cb_purge() cancels the alarm of
 * every device that it finds marked. The address of the callback names the module. A return address would not: a call that
 * is the last statement of a function returns to the caller of that function.
 *
 * An unload that runs on another core may take the mark back and cancel between the mark and the alarm, and would find
 * nothing after that. So the mark is set again behind the alarm: the next pass of the unload finds it. Interrupts are masked
 * from the first mark to the second, because the unload can end a thread only where it can be interrupted.
 * "timer" 클래스에서 적재형 모듈에 제공하는 알람 설정 함수다. 콜백은 드라이버가 보관하므로 다른 곳에서는 모듈이 콜백을
 * 등록했는지 알 수 없다. 따라서 모듈이 장치 참조를 잡고 알람 설정 전에 참조에 표시를 남겨야 한다. 모듈을 내릴 때
 * kw_dev_cb_purge()가 표시된 모든 장치의 알람을 취소한다. 모듈은 콜백 주소로 식별한다. 함수의 마지막 문장에서 호출하면 그
 * 함수를 부른 쪽으로 돌아갈 수 있어 반환 주소로는 식별할 수 없다. 다른 코어에서 모듈을 내리는 중에 표시와 알람 설정 사이에
 * 표시를 지우고 취소하면 그 뒤에는 아무것도 찾지 못한다. 그래서 알람을 설정한 뒤 다시 표시해 다음 검사에서 찾게 한다. 모듈을
 * 내릴 때 스레드는 인터럽트가 가능한 지점에서만 끝낼 수 있으므로 첫 표시부터 두 번째 표시까지 인터럽트를 마스킹한다. */
#include <kw/drivers/timer.h>
#include <kw/kw_export.h>
#include "core/kw_core.h"

#if KW_CFG_MODULES
/* set: the operation of the driver, n: its count or its period.
 * set은 드라이버의 연산, n은 카운트 값 또는 주기다. */
static int set_marked(const struct kw_device *dev, int (*set)(const struct kw_device *, uint32_t, kw_hwtimer_cb_t, void *),
                      uint32_t n, kw_hwtimer_cb_t cb, void *arg)
{
    const void *in_module = (const void *)(uintptr_t)cb;
    uint32_t key = kw_irq_lock();
    int r = KW_EPERM;

    if (kw_dev_hold_mark(dev, in_module) == KW_OK) {
        r = set(dev, n, cb, arg);
        if (r == KW_OK && kw_dev_hold_mark(dev, in_module) != KW_OK) {      /* the hold has gone: nobody would cancel it
             * 참조가 사라져 취소할 주체가 없다. */
            (void)KW_API(dev, struct kw_timer_ops)->cancel_alarm(dev);
            r = KW_EPERM;
        }
    }
    kw_irq_unlock(key);
    return r;
}

int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    KW_DEVICE_REQUIRE(TIMER, dev);
    if (cb == NULL)
        return KW_EINVAL;
    return set_marked(dev, KW_API(dev, struct kw_timer_ops)->set_alarm, count, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_alarm, kw_timer_mod_set_alarm);

int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    KW_DEVICE_REQUIRE(TIMER, dev);
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);

    if (cb == NULL)
        return KW_EINVAL;
    if (ops->set_periodic == NULL)
        return KW_ENOTSUP;
    return set_marked(dev, ops->set_periodic, period, cb, arg);
}
KW_EXPORT_AS(timer, kw_hwtimer_set_periodic, kw_timer_mod_set_periodic);
#endif
