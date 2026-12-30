/**
 * @file
 * \~english @brief Class "watchdog" (KW_CLASS_WATCHDOG): watchdogs, which reset the chip when nobody feeds them in time.
 *
 *           A watchdog may run before the firmware does, started by the chip or by an earlier stage. Its device is probed early,
 *           by kw_dev_init(0): the driver feeds it and sets the time-out of the devicetree (timeout-sec), but neither starts nor
 *           stops it. From then on the application feeds: with kw_wdt_feed(), or with the feeder thread kw_wdt_service_start().
 *           While a trial of a new firmware is not confirmed the driver leaves a running watchdog alone, see kw_wdt_trial_hold().
 *
 *           Contexts: "thread" with interrupts enabled, "boot" before the calling core schedules, "any" also an interrupt handler
 *           and code with interrupts masked.
 * \~korean  @brief 제때 갱신하지 않으면 칩을 리셋하는 워치독 클래스 "watchdog"(KW_CLASS_WATCHDOG).
 *           칩이나 이전 부팅 단계가 시작해 펌웨어보다 먼저 동작할 수 있다. kw_dev_init(0)이 초기에 장치를 probe한다. 드라이버가
 *           워치독을 갱신하고 devicetree의 제한 시간(timeout-sec)을 설정하지만 시작하거나 멈추지는 않는다. 이후에는 응용이
 *           kw_wdt_feed() 또는 kw_wdt_service_start()로 만든 스레드로 갱신한다. 새 펌웨어의 시험 부팅이 확정되지 않은 동안에는
 *           실행 중인 워치독을 드라이버가 건드리지 않는다(kw_wdt_trial_hold() 참고). "스레드"는 인터럽트를 켠 상태, "부팅"은 호출
 *           코어가 스케줄링을 시작하기 전이다. "어느 문맥에서나"에는 인터럽트 핸들러와 인터럽트를 마스킹한 코드도 포함한다.
 */
#ifndef KW_DRIVERS_WATCHDOG_H
#define KW_DRIVERS_WATCHDOG_H

#include <kw/device.h>
#include <kw/linker.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Operations of a watchdog.
 *           The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are appended.
 * \~korean  @brief 워치독 연산.
 *           필수 연산을 앞에 두고(classes.json의 "mandatory-ops"는 3) 새 연산은 뒤에 붙인다.
 */
struct kw_watchdog_ops {
    /**
     * \~english @brief Starts counting with the time-out in force; feeds if it runs already.
     * \~korean  @brief 현재 제한 시간으로 카운트를 시작한다.
     *           이미 동작 중이면 갱신한다.
     */
    int      (*start)(const struct kw_device *dev);
    /**
     * \~english @brief Starts the count again.
     *           Never blocks: handlers call it.
     * \~korean  @brief 카운트를 다시 시작한다.
     *           핸들러에서 호출하므로 블록하지 않는다.
     */
    int      (*feed)(const struct kw_device *dev);
    /**
     * \~english @brief Sets the time until the reset, rounded up to what the hardware can do, and feeds if it runs.
     * \~korean  @brief 리셋까지 남은 시간을 하드웨어가 지원하는 값으로 올림해 설정하고 동작 중이면 갱신한다.
     */
    int      (*set_timeout)(const struct kw_device *dev, uint32_t ms);
    /**
     * \~english @brief Optional.
     *           Stops counting; absent for hardware that cannot be stopped.
     * \~korean  @brief 선택 사항.
     *           카운트를 멈춘다. 멈출 수 없는 하드웨어에는 없다.
     */
    int      (*stop)(const struct kw_device *dev);
    /**
     * \~english @brief Optional.
     *           Time-out in force in ms, what set_timeout has really achieved. 0: unknown.
     * \~korean  @brief 선택 사항.
     *           set_timeout이 실제 설정한 제한 시간(ms). 0이면 알 수 없다.
     */
    uint32_t (*get_timeout)(const struct kw_device *dev);
    /**
     * \~english @brief Optional.
     *           Milliseconds until the reset. 0: it does not run.
     * \~korean  @brief 선택 사항.
     *           리셋까지 남은 시간(ms). 0이면 동작 중이 아니다.
     */
    uint32_t (*time_left)(const struct kw_device *dev);
    /**
     * \~english @brief Optional.
     *           KW_WDT_ST_* bits.
     * \~korean  @brief 선택 사항.
     *           KW_WDT_ST_* 비트
     */
    uint32_t (*status)(const struct kw_device *dev);
};
_Static_assert(sizeof(struct kw_watchdog_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/**
 * \~english @brief Bits of kw_wdt_status().
 * \~korean  @brief kw_wdt_status()의 비트
 */
#define KW_WDT_ST_RUNNING     0x01u     /**<
     * \~english @brief it counts, perhaps since before the firmware
     * \~korean  @brief 카운트 중이다.
     *           펌웨어 시작 전부터일 수도 있다.
     */
#define KW_WDT_ST_RESET_CAUSE 0x02u     /**<
     * \~english @brief the last reset of the chip came from this watchdog
     * \~korean  @brief 칩의 마지막 리셋 원인이 이 워치독이다.
     */

/* ---- use --------------------------------------------------------------------------------------------
 * 사용법 */
/**
 * \~english @brief `dev`: a device of class watchdog.
 *           The user of one that a loadable driver serves calls kw_dev_get() before its first call.
 * \~korean  @brief `dev`는 watchdog 클래스 장치다.
 *           적재형 드라이버가 맡은 장치를 쓰려면 첫 호출 전에 kw_dev_get()을 호출한다.
 */

/**
 * \~english @brief Starts the watchdog with the time-out in force; feeds it if it runs already.
 *           KW_OK; KW_ENODEV: the device is not ready. Thread or boot.
 * \~korean  @brief 현재 제한 시간으로 워치독을 시작한다.
 *           이미 동작 중이면 갱신한다. 성공은 KW_OK, 장치가 준비되지 않았으면 KW_ENODEV다. 스레드나 부팅 중에 호출한다.
 */
KW_THIN int kw_wdt_start(const struct kw_device *dev);

/**
 * \~english @brief Starts the count again: the next reset is one time-out away.
 *           Never blocks. KW_OK; KW_ENODEV: the device is not ready. Any context.
 * \~korean  @brief 카운트를 다시 시작한다.
 *           다음 리셋까지 제한 시간만큼 남는다. 블록하지 않는다. 성공은 KW_OK, 장치가 준비되지 않았으면 KW_ENODEV다. 어느
 *           문맥에서나 호출한다.
 */
KW_THIN int kw_wdt_feed(const struct kw_device *dev);

/**
 * \~english @brief Sets the time until the reset to `ms` milliseconds, rounded up to what the hardware can do, and feeds the
 *           watchdog if it runs.
 *           KW_OK; KW_EINVAL: 0, or more than the hardware can do; KW_ENODEV: the device is not ready. Thread or boot.
 * \~korean  @brief 리셋까지의 시간을 `ms`밀리초에서 하드웨어가 지원하는 값으로 올림해 설정하고 워치독이 동작 중이면 갱신한다.
 *           성공은 KW_OK, 0이거나 하드웨어 한도를 넘으면 KW_EINVAL, 장치가 준비되지 않았으면 KW_ENODEV다. 스레드나 부팅 중에
 *           호출한다.
 */
KW_THIN int kw_wdt_set_timeout(const struct kw_device *dev, uint32_t ms);

/**
 * \~english @brief Stops the watchdog.
 *           KW_OK, also if it did not run; KW_ENOTSUP: the hardware cannot be stopped; KW_EPERM, always, with KW_CFG_WDT_NOWAYOUT
 *           = 1; KW_ENODEV: the device is not ready. Thread or boot.
 * \~korean  @brief 워치독을 멈춘다.
 *           이미 멈춰 있어도 KW_OK다. 하드웨어가 정지를 지원하지 않으면 KW_ENOTSUP이다. KW_CFG_WDT_NOWAYOUT = 1이면 항상
 *           KW_EPERM이다. 장치가 준비되지 않았으면 KW_ENODEV다. 스레드나 부팅 중에 호출한다.
 */
KW_THIN int kw_wdt_stop(const struct kw_device *dev);

/**
 * \~english @brief Returns the time-out in force in milliseconds; 0: unknown, or the device is not ready.
 *           Any context.
 * \~korean  @brief 현재 제한 시간을 밀리초 단위로 반환한다.
 *           알 수 없거나 장치가 준비되지 않았으면 0이다. 어느 문맥에서나 호출한다.
 */
KW_THIN uint32_t kw_wdt_get_timeout(const struct kw_device *dev);

/**
 * \~english @brief Returns the milliseconds until the reset; 0: it does not run or the hardware does not tell, or the device is
 *           not ready.
 *           Any context.
 * \~korean  @brief 리셋까지 남은 밀리초를 반환한다.
 *           동작 중이 아니거나 하드웨어가 알려 주지 않거나 장치가 준비되지 않았으면 0이다. 어느 문맥에서나 호출한다.
 */
KW_THIN uint32_t kw_wdt_time_left(const struct kw_device *dev);

/**
 * \~english @brief Returns KW_WDT_ST_* bits; 0 also when the hardware does not tell or the device is not ready.
 *           Any context.
 * \~korean  @brief KW_WDT_ST_* 비트를 반환한다.
 *           하드웨어가 알려 주지 않거나 장치가 준비되지 않아도 0이다. 어느 문맥에서나 호출한다.
 */
KW_THIN uint32_t kw_wdt_status(const struct kw_device *dev);

#ifndef KW_MODULE_BUILD
KW_THIN int kw_wdt_start(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(WATCHDOG, dev);
    return KW_API(dev, struct kw_watchdog_ops)->start(dev);
}
KW_THIN int kw_wdt_feed(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(WATCHDOG, dev);
    return KW_API(dev, struct kw_watchdog_ops)->feed(dev);
}
KW_THIN int kw_wdt_set_timeout(const struct kw_device *dev, uint32_t ms)
{
    KW_DEVICE_REQUIRE(WATCHDOG, dev);
    return KW_API(dev, struct kw_watchdog_ops)->set_timeout(dev, ms);
}
KW_THIN int kw_wdt_stop(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(WATCHDOG, dev);
#if KW_CFG_WDT_NOWAYOUT                 /* here and so in the real function, too: no module can stop it either
                                         * 여기와 실제 함수에 모두 적용하므로 모듈도 멈출 수 없다. */
    (void)dev;
    return KW_EPERM;
#else
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->stop != NULL ? ops->stop(dev) : KW_ENOTSUP;
#endif
}
KW_THIN uint32_t kw_wdt_get_timeout(const struct kw_device *dev)
{
    if (!KW_DEVICE_IS(WATCHDOG, dev))
        return 0u;
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->get_timeout != NULL ? ops->get_timeout(dev) : 0u;
}
KW_THIN uint32_t kw_wdt_time_left(const struct kw_device *dev)
{
    if (!KW_DEVICE_IS(WATCHDOG, dev))
        return 0u;
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->time_left != NULL ? ops->time_left(dev) : 0u;
}
KW_THIN uint32_t kw_wdt_status(const struct kw_device *dev)
{
    if (!KW_DEVICE_IS(WATCHDOG, dev))
        return 0u;
    const struct kw_watchdog_ops *ops = KW_API(dev, struct kw_watchdog_ops);

    return ops->status != NULL ? ops->status(dev) : 0u;
}
#endif

/* ---- feeder thread (KW_CFG_WDT_SERVICE) --------------------------------------------------------------
 * 워치독 갱신 스레드(KW_CFG_WDT_SERVICE) */
/**
 * \~english @brief Creates a thread of priority `prio` that starts the watchdog and feeds it every `period_ms` milliseconds.
 *           One per image. A low priority proves that threads of that priority still run. stack, stack_size: memory of the
 *           thread, as for kw_thread_create(); it stays in use until kw_wdt_service_stop() has returned. period_ms: at most half
 *           the time-out. KW_OK; KW_EBUSY: it runs already; KW_EINVAL: bad period, stack or priority; KW_ENODEV: the device is
 *           not ready; KW_EPERM: a trial is not confirmed (kw_wdt_trial_hold()): nothing was started, call it again after
 *           kw_update_confirm(). Thread, or boot between kw_dev_init(0) and kw_kernel_start().
 *
 *           A firmware that may find a running watchdog (KW_BOOT_F_WDT) calls it at boot, because kw_dev_init(1) can last longer
 *           than the time-out: an SPI flash finishes an erase, an eMMC tries again. Those waits sleep, so the feeder runs; the
 *           longest stretch in which a probe polls without sleeping is about 1 s. On one core period_ms + 1000 must be below the
 *           time-out, or the feeder more urgent than the thread that calls kw_dev_init(1).
 * \~korean  @brief 우선순위 `prio`의 스레드를 만들어 워치독을 시작하고 `period_ms`밀리초마다 갱신한다.
 *           이미지당 하나다. 낮은 우선순위를 쓰면 해당 우선순위의 스레드도 계속 실행되는지 확인할 수 있다. stack과 stack_size는
 *           kw_thread_create()처럼 주는 스레드용 메모리이며 kw_wdt_service_stop()이 반환할 때까지 사용한다. period_ms는 최대 제한
 *           시간의 절반이다. 성공은 KW_OK, 이미 동작 중이면 KW_EBUSY, 주기, 스택 또는 우선순위가 잘못됐으면 KW_EINVAL, 장치가
 *           준비되지 않았으면 KW_ENODEV다. 시험 부팅을 확정하지 않았으면(kw_wdt_trial_hold()) KW_EPERM이다. 아무것도 시작되지
 *           않았으므로 kw_update_confirm() 뒤 다시 호출한다. 스레드에서 또는 부팅 중 kw_dev_init(0)과 kw_kernel_start() 사이에
 *           호출한다. 이미 동작 중인 워치독(KW_BOOT_F_WDT)을 만날 수 있는 펌웨어는 부팅 중에 호출한다. SPI 플래시가 지우기를
 *           마치거나 eMMC가 재시도하는 동안 kw_dev_init(1)이 제한 시간보다 길어질 수 있기 때문이다. 이런 대기 중에는 잠들어 갱신
 *           스레드가 실행된다. probe가 잠들지 않고 연속으로 폴링하는 최장 시간은 약 1 s다. 단일 코어에서는 period_ms + 1000이
 *           제한 시간보다 작거나 갱신 스레드의 우선순위가 kw_dev_init(1)을 호출하는 스레드보다 높아야 한다.
 */
int kw_wdt_service_start(const struct kw_device *dev, uint32_t period_ms, void *stack, uint32_t stack_size, uint8_t prio);

/**
 * \~english @brief Ends the feeder thread and waits for it: on return the stack may be used for something else.
 *           The watchdog keeps running; somebody else has to feed it now. KW_OK; KW_EINVAL: there is no feeder, or the feeder
 *           itself calls; KW_EISR: the caller may not block: the feeder ends, but the stack is free only after a second call.
 *           Thread; blocks for one feed at most.
 * \~korean  @brief 갱신 스레드를 끝내고 종료를 기다린다.
 *           반환 후 스택은 다른 용도로 써도 된다. 워치독은 계속 동작하므로 이제 다른 쪽에서 갱신해야 한다. 성공은 KW_OK, 갱신
 *           스레드가 없거나 그 스레드 자체가 호출하면 KW_EINVAL이다. 호출자가 블록할 수 없으면 KW_EISR다. 이때 갱신 스레드는
 *           끝나지만 다시 한 번 호출한 뒤에야 스택을 쓸 수 있다. 스레드에서 호출하며 최대 한 번의 갱신만큼 블록한다.
 */
int kw_wdt_service_stop(void);

/**
 * \~english @brief Returns 1 while the watchdog that runs is the deadline of a trial start that nobody has confirmed:
 *           kw_boot_trial_pending() of kw/boot.h, and KW_BOOT_F_WDT in the information block.
 *           A driver then does not touch it in probe() and refuses to suspend, and no feeder starts. Else 0; always 0 with
 *           KW_CFG_BOOT = 0. For watchdog drivers and supervision. Any context.
 * \~korean  @brief 실행 중인 워치독이 아직 확정하지 않은 시험 부팅의 시간 제한을 맡고 있으면 1을 반환한다.
 *           kw/boot.h의 kw_boot_trial_pending()과 정보 블록의 KW_BOOT_F_WDT를 확인한다. 이때 드라이버는 probe()에서 워치독을
 *           건드리지 않고 절전 진입을 거부하며 갱신 스레드도 시작하지 않는다. 그 밖에는 0이고 KW_CFG_BOOT = 0이면 항상 0이다.
 *           워치독 드라이버와 감시 기능용이다. 어느 문맥에서나 호출한다.
 */
int kw_wdt_trial_hold(void);

/* ---- drivers in loadable modules ------------------------------------------------------------------
 * 동적으로 로드하는 모듈의 드라이버 */
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable watchdog driver calls instead of kw_driver_register(), whose arguments, results and context it
 *           has.
 *           Thread.
 * \~korean  @brief 적재형 워치독 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다. 스레드에서 호출한다.
 */
int kw_watchdog_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_WATCHDOG_H / KW_DRIVERS_WATCHDOG_H 헤더 가드 */
