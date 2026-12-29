/**
 * @file
 * \~english @brief Class "timer" (KW_CLASS_TIMER): hardware timers with one alarm each.
 *
 *           A timer is a free-running up-counter modulo 2^32 that runs while its device is ready. The driver of a narrower or a
 *           down-counting unit presents this view. The alarm of a device has one user: whoever sets it replaces what was there.
 *           The device of /chosen/kw,system-timer belongs to the kernel (kw/systimer.h); others may read it, nothing else.
 *
 *           Kernel timers (kw_timer_start() of kw/kw.h) are the first choice: any number of them, in ticks. This class is for
 *           what needs a finer step than a tick or an exact interval.
 *
 *           Contexts: "thread" with interrupts enabled, "boot" before the calling core schedules, "any" also an interrupt
 *           handler, masked interrupts and a held spinlock.
 * \~korean  @brief 알람을 하나씩 갖는 하드웨어 타이머 클래스 "timer"(KW_CLASS_TIMER).
 *           장치가 준비된 동안 타이머는 2^32에서 0으로 돌아가며 계속 증가한다. 비트 폭이 작거나 감소하는 타이머도 드라이버가 이
 *           방식으로 보이게 한다. 장치의 알람은 사용자 한 명만 쓴다. 누가 설정하든 기존 알람을 대체한다. /chosen/kw,system-timer
 *           장치는 커널(kw/systimer.h)이 소유하며 다른 사용자는 읽기만 할 수 있다. 먼저 커널 타이머(kw/kw.h의 kw_timer_start())를
 *           고려한다. 틱 단위로 개수 제한 없이 쓸 수 있다. 틱보다 세밀한 단위나 정확한 간격이 필요할 때 이 클래스를 쓴다.
 *           "스레드"는 인터럽트가 켜진 상태, "부팅"은 호출 코어가 스케줄링을 시작하기 전이다. "어느 문맥에서나"에는 인터럽트
 *           핸들러, 인터럽트를 마스킹한 상태와 스핀락을 잡은 상태도 포함한다.
 */
#ifndef KW_DRIVERS_TIMER_H
#define KW_DRIVERS_TIMER_H

#include <kw/device.h>
#include <kw/linker.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief What an alarm calls.
 *           Interrupt handler of the timer, no lock held. It may call kw_hwtimer_set_alarm(), kw_hwtimer_set_periodic() and
 *           kw_hwtimer_cancel_alarm() for the same device. arg: from the call that set the alarm.
 * \~korean  @brief 알람이 호출하는 함수.
 *           타이머의 인터럽트 핸들러에서 락 없이 실행한다. 같은 장치에 kw_hwtimer_set_alarm(), kw_hwtimer_set_periodic(),
 *           kw_hwtimer_cancel_alarm()을 호출할 수 있다. arg는 알람을 설정할 때 준 값이다.
 */
typedef void (*kw_hwtimer_cb_t)(void *arg);

/**
 * \~english @brief Operations of a timer.
 *           The mandatory ones come first: "mandatory-ops": 4 in classes.json. New operations are appended.
 * \~korean  @brief 타이머 연산.
 *           필수 연산을 앞에 두고(classes.json의 "mandatory-ops"는 4) 새 연산은 뒤에 붙인다.
 */
struct kw_timer_ops {
    /**
     * \~english @brief Present count.
     *           Takes no lock.
     * \~korean  @brief 현재 카운터 값.
     *           락을 잡지 않는다.
     */
    uint32_t (*read)(const struct kw_device *dev);
    /**
     * \~english @brief Counts per second behind the prescaler; constant while the device is ready.
     *           0: unknown.
     * \~korean  @brief 프리스케일러를 거친 뒤 초당 카운트 수.
     *           장치가 준비된 동안 일정하며 0이면 알 수 없다.
     */
    uint32_t (*get_freq)(const struct kw_device *dev);
    /**
     * \~english @brief One-shot alarm: cb(arg) once, in the handler, when the counter reaches `count`, never before.
     *           A count 0 to 2^31 - 1 steps behind the counter has passed: as soon as possible, through the interrupt, never from
     *           inside this call.
     * \~korean  @brief 일회성 알람.
     *           카운터가 `count`에 도달하면 핸들러에서 cb(arg)를 한 번 호출하며 그전에는 호출하지 않는다. 현재 카운터보다 0~2^31
     *           - 1단계 뒤인 값은 이미 지난 것으로 본다. 이 호출 안에서 실행하지 않고 가능한 한 빨리 인터럽트를 통해 호출한다.
     */
    int      (*set_alarm)(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
    /**
     * \~english @brief Ends alarm and periodic mode.
     *           On return no callback runs on another core and none comes any more, also if the callback was about to set the
     *           next alarm: until then the two calls that set one answer KW_EBUSY.
     * \~korean  @brief 알람과 주기 모드를 끝낸다.
     *           콜백이 다음 알람을 설정하려던 중이어도 반환 시 다른 코어에서 실행 중인 콜백이 없고 더는 호출되지 않는다. 그때까지
     *           알람을 설정하는 두 함수는 KW_EBUSY를 반환한다.
     */
    int      (*cancel_alarm)(const struct kw_device *dev);
    /**
     * \~english @brief Optional.
     *           cb(arg) every `period` counts, without drift: a handler that comes late does not move the next one, and one that
     *           comes later than a whole period is called again at once.
     * \~korean  @brief 선택 사항.
     *           `period`카운트마다 밀림 없이 cb(arg)를 호출한다. 핸들러가 늦어져도 다음 시점은 바꾸지 않는다. 한 주기보다
     *           늦었다면 바로 다시 호출한다.
     */
    int      (*set_periodic)(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
};
_Static_assert(sizeof(struct kw_timer_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/* ---- use --------------------------------------------------------------------------------------------
 * 사용법 */
/**
 * \~english @brief `dev`: a device of class timer.
 *           The user of a timer that a loadable driver serves calls kw_dev_get() before its first call. A loadable module calls
 *           it for every timer whose alarm it sets.
 * \~korean  @brief `dev`는 timer 클래스 장치다.
 *           적재형 드라이버가 맡은 타이머를 쓰려면 첫 호출 전에 kw_dev_get()을 호출한다. 적재형 모듈은 알람을 설정할 모든
 *           타이머에 이를 호출한다.
 */

/**
 * \~english @brief Returns the present count.
 *           The device must be ready. Any context, takes no lock.
 * \~korean  @brief 현재 카운터 값을 반환한다.
 *           장치가 준비돼 있어야 한다. 어느 문맥에서나 호출하며 락을 잡지 않는다.
 */
KW_THIN uint32_t kw_hwtimer_read(const struct kw_device *dev);

/**
 * \~english @brief Returns the counts per second; constant while the device is ready.
 *           0: unknown, or the device is not ready. Any context.
 * \~korean  @brief 초당 카운트 수를 반환한다.
 *           장치가 준비된 동안 일정하다. 0이면 알 수 없거나 장치가 준비되지 않았다. 어느 문맥에서나 호출한다.
 */
KW_THIN uint32_t kw_hwtimer_get_freq(const struct kw_device *dev);

/**
 * \~english @brief Calls cb(arg) once, in the interrupt handler of the timer, when the counter reaches `count`, never before.
 *           At most 2^31 - 1 counts ahead: a count that lies 0 to 2^31 - 1 steps behind the counter has passed, and the callback
 *           comes as soon as the interrupt can be taken, never from inside this call. Replaces a pending alarm or the periodic
 *           mode. KW_OK; KW_EINVAL: cb is NULL; KW_EBUSY: a cancel waits for the callback that is running, nothing is set;
 *           KW_ENODEV: the device is not ready; KW_EPERM: the module that contains cb holds no reference on the device
 *           (kw_dev_get()). When a module is unloaded its alarm is cancelled. Any context.
 * \~korean  @brief 카운터가 `count`에 도달하면 타이머의 인터럽트 핸들러에서 cb(arg)를 한 번 호출한다.
 *           그전에는 호출하지 않는다. 앞으로 최대 2^31 - 1카운트까지 지정할 수 있다. 현재보다 0~2^31 - 1단계 뒤인 값은 이미 지난
 *           것으로 보고 가능한 첫 인터럽트에서 호출한다. 이 호출 안에서 실행하지 않는다. 대기 중인 알람이나 주기 모드를 대체한다.
 *           성공은 KW_OK, cb가 NULL이면 KW_EINVAL이다. 취소 처리가 실행 중인 콜백을 기다리면 아무것도 설정하지 않고 KW_EBUSY를
 *           반환한다. 장치가 준비되지 않았으면 KW_ENODEV, cb가 속한 모듈이 장치 참조(kw_dev_get())를 잡지 않았으면 KW_EPERM이다.
 *           모듈을 내리면 해당 알람이 취소된다. 어느 문맥에서나 호출한다.
 */
KW_THIN int kw_hwtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);

/**
 * \~english @brief Ends the alarm or the periodic mode.
 *           On return the callback does not run on any other core and will not be called again, also if it was about to set the
 *           next alarm. Waits for a callback that is running, so its caller must not hold a lock that the callback takes. KW_OK,
 *           also when nothing was pending; KW_ENODEV: the device is not ready. Thread, boot, or the alarm callback itself; not
 *           another interrupt handler, which could not wait for a callback on another core.
 * \~korean  @brief 알람이나 주기 모드를 끝낸다.
 *           콜백이 다음 알람을 설정하려던 중이어도 반환 시 다른 코어에서 실행 중인 콜백이 없고 더는 호출되지 않는다. 실행 중인
 *           콜백을 기다리므로 호출자가 콜백에서 잡을 락을 잡고 있으면 안 된다. 대기 중인 알람이 없어도 KW_OK다. 장치가 준비되지
 *           않았으면 KW_ENODEV다. 스레드, 부팅 중 또는 알람 콜백 자체에서 호출한다. 다른 인터럽트 핸들러는 다른 코어의 콜백을
 *           기다릴 수 없어 호출하지 못한다.
 */
KW_THIN int kw_hwtimer_cancel_alarm(const struct kw_device *dev);

/**
 * \~english @brief Calls cb(arg) in the interrupt handler every `period` counts, the first time one period from now, without
 *           drift.
 *           After a handler that came later than a whole period the missed calls follow at once, so their number stays right. The
 *           period (2 to 2^31 - 1) must be longer than the handler takes. Replaces a pending alarm. KW_OK; KW_EINVAL: cb is NULL
 *           or the period is out of range; KW_ENOTSUP: the timer has no periodic mode; KW_EBUSY, KW_ENODEV, KW_EPERM: as
 *           kw_hwtimer_set_alarm(). Any context.
 * \~korean  @brief 지금부터 한 주기 뒤에 처음으로, 이후 `period`카운트마다 밀림 없이 인터럽트 핸들러에서 cb(arg)를 호출한다.
 *           핸들러가 한 주기보다 늦으면 빠진 호출을 바로 이어서 실행해 횟수를 맞춘다. 주기(2~2^31 - 1)는 핸들러 실행 시간보다
 *           길어야 한다. 대기 중인 알람을 대체한다. 성공은 KW_OK, cb가 NULL이거나 주기가 범위를 벗어나면 KW_EINVAL, 주기 모드가
 *           없으면 KW_ENOTSUP이다. KW_EBUSY, KW_ENODEV, KW_EPERM은 kw_hwtimer_set_alarm()과 같다. 어느 문맥에서나 호출한다.
 */
KW_THIN int kw_hwtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);

#ifndef KW_MODULE_BUILD
KW_THIN uint32_t kw_hwtimer_read(const struct kw_device *dev)
{
    if (!KW_DEVICE_IS(TIMER, dev))
        return 0u;
    return KW_API(dev, struct kw_timer_ops)->read(dev);
}
KW_THIN uint32_t kw_hwtimer_get_freq(const struct kw_device *dev)
{
    if (!KW_DEVICE_IS(TIMER, dev))
        return 0u;
    return KW_API(dev, struct kw_timer_ops)->get_freq(dev);
}
KW_THIN int kw_hwtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    KW_DEVICE_REQUIRE(TIMER, dev);
    return KW_API(dev, struct kw_timer_ops)->set_alarm(dev, count, cb, arg);
}
KW_THIN int kw_hwtimer_cancel_alarm(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(TIMER, dev);
    return KW_API(dev, struct kw_timer_ops)->cancel_alarm(dev);
}
KW_THIN int kw_hwtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    KW_DEVICE_REQUIRE(TIMER, dev);
    const struct kw_timer_ops *ops = KW_API(dev, struct kw_timer_ops);

    return ops->set_periodic != NULL ? ops->set_periodic(dev, period, cb, arg) : KW_ENOTSUP;
}
#endif

/**
 * \~english @brief Converts microseconds to counts of this timer, rounded up; 0x7FFFFFFF if that is less than the result.
 *           Exact for every frequency, with 32-bit divisions only. For set-up code: about 1,000 cycles on a Cortex-M0. The device
 *           must be ready. Any context.
 * \~korean  @brief 마이크로초를 이 타이머의 카운트 수로 변환해 올림한다.
 *           결과가 0x7FFFFFFF보다 크면 0x7FFFFFFF를 쓴다. 32비트 나눗셈만으로 모든 주파수에서 정확하다. 설정 코드용이며
 *           Cortex-M0에서 약 1,000사이클이 걸린다. 장치가 준비돼 있어야 한다. 어느 문맥에서나 호출한다.
 */
uint32_t kw_hwtimer_us_to_counts(const struct kw_device *dev, uint32_t us);

/* ---- drivers in loadable modules ------------------------------------------------------------------
 * 동적으로 로드하는 모듈의 드라이버 */
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable timer driver calls instead of kw_driver_register(), whose arguments, results and context it
 *           has.
 *           Thread.
 * \~korean  @brief 적재형 타이머 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다. 스레드에서 호출한다.
 */
int kw_timer_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/**
 * \~english @brief What a module gets under the names kw_hwtimer_set_alarm and kw_hwtimer_set_periodic
 *           (drivers/timer/timer_mod.c): the same calls, but refused with KW_EPERM unless the module that contains cb
 *           holds a reference on the device.
 *           The reference is marked, and the unload of the module cancels the alarm. Not for built-in code. Any context.
 * \~korean  @brief 모듈이 kw_hwtimer_set_alarm과 kw_hwtimer_set_periodic이라는 이름으로 받는 함수다(drivers/timer/timer_mod.c).
 *           같은 동작을 하되 cb가 속한 모듈이 장치 참조를 잡지 않았으면 KW_EPERM으로 거부한다. 참조에 표시를 남기며 모듈을 내릴
 *           때 알람을 취소한다. 내장 코드용이 아니다. 어느 문맥에서나 호출한다.
 */
int kw_timer_mod_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg);
int kw_timer_mod_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_TIMER_H / KW_DRIVERS_TIMER_H 헤더 가드 */
