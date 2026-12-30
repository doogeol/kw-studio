/* Class core "watchdog": the feeder thread, and what the drivers ask about a trial start. The watchdog itself is reached by
 * one jump into its driver.
 * "watchdog" 클래스 코어. 갱신 스레드와 드라이버가 시험 부팅을 확인할 때 쓰는 기능이다. 워치독 자체에는 드라이버로 한 번
 * 분기해 접근한다. */
#include <kw/boot.h>
#include <kw/drivers/watchdog.h>
#include <kw/kw.h>
#include <kw/kw_atomic.h>
#include <kw/kw_export.h>

int kw_wdt_trial_hold(void)
{
#if KW_CFG_BOOT
    const struct kw_boot_info *info = kw_boot_info();

    return kw_boot_trial_pending() && info != NULL && (info->flags & KW_BOOT_F_WDT) != 0u;
#else
    return 0;
#endif
}

#if KW_CFG_WDT_SERVICE
enum { IDLE, CHANGING, RUNNING };

/* `state` is under the lock; CHANGING belongs to the one who has set it.
 * `state`는 락으로 보호한다. CHANGING은 설정한 쪽이 소유한다. */
static struct {
    kw_thread_t  thread;
    kw_sem_t     wake;
    const struct kw_device *dev;
    uint32_t     ticks;             /* between two feeds / 두 갱신 사이의 시간 */
    kw_atomic_t  run;               /* 0: the feeder ends / 0이면 갱신 스레드 종료 */
    kw_spinlock_t lock;
    uint8_t      state;
} svc;

/* Moves the state on if it is `from`. Returns whether it was.
 * 상태가 `from`과 같으면 다음 상태로 옮긴다. 같았는지 반환한다. */
static int step(uint32_t from, uint32_t to)
{
    uint32_t key = kw_spin_lock(&svc.lock);
    int was = svc.state == from;

    if (was)
        svc.state = (uint8_t)to;
    kw_spin_unlock(&svc.lock, key);
    return was;
}

static void feeder(void *arg)
{
    int r = KW_ENODEV;

    (void)arg;
    /* A suspended device refuses both calls, which is no reason to end. Its driver starts the watchdog again when it resumes,
     * but only one that ran before: so the start, which feeds, too, is repeated until it has succeeded once.
     * 절전 상태의 장치가 두 호출을 거부해도 종료할 이유는 없다. 드라이버는 복귀할 때 이전에 동작하던 워치독만 다시 시작한다.
     * 그래서 한 번 성공할 때까지 갱신도 함께 하는 시작 호출을 반복한다. */
    while (kw_atomic_get(&svc.run) != 0u) {
        if (r != KW_OK)
            r = kw_wdt_start(svc.dev);
        else
            (void)kw_wdt_feed(svc.dev);
        (void)kw_sem_take(&svc.wake, svc.ticks);
    }
}

int kw_wdt_service_start(const struct kw_device *dev, uint32_t period_ms, void *stack, uint32_t stack_size, uint8_t prio)
{
    KW_DEVICE_REQUIRE(WATCHDOG, dev);
    int r;

    if (kw_wdt_trial_hold())
        return KW_EPERM;
    if (period_ms == 0u || period_ms > 0x7FFFFFFFu / KW_CFG_TICK_HZ)
        return KW_EINVAL;
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (!step(IDLE, CHANGING))
        return KW_EBUSY;
    svc.dev = dev;
    svc.ticks = (period_ms * KW_CFG_TICK_HZ) / 1000u;
    if (svc.ticks == 0u)
        svc.ticks = 1u;
    kw_atomic_set(&svc.run, 1u);
    kw_sem_init(&svc.wake, 0, 1);
    r = kw_thread_create(&svc.thread, "wdt", feeder, NULL, stack, stack_size, prio, KW_AFFINITY_ANY);
    (void)step(CHANGING, r == KW_OK ? RUNNING : IDLE);
    return r;
}

int kw_wdt_service_stop(void)
{
    int r;

    if (kw_thread_self() == &svc.thread || !step(RUNNING, CHANGING))
        return KW_EINVAL;
    kw_atomic_set(&svc.run, 0u);
    (void)kw_sem_give(&svc.wake);
    r = kw_thread_join(&svc.thread, KW_FOREVER);
    (void)step(CHANGING, r == KW_OK ? IDLE : RUNNING);      /* the caller may not block: it has to ask again
                                                             * 호출자가 블록할 수 없어 다시 요청해야 한다. */
    return r;
}
#endif

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_watchdog_ops.
 * 내보내기 키에 struct kw_watchdog_ops를 포함하려고 별도 함수로 둔다. */
int kw_watchdog_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(watchdog_drv, "kw/drivers/watchdog.h");
KW_EXPORT_RULE(watchdog_drv, "const " KW_EXPORT_CODES " KW_WDT_ST_RUNNING KW_WDT_ST_RESET_CAUSE");
KW_EXPORT_ATTR(watchdog_drv, kw_watchdog_driver_register, kw_watchdog_driver_register, "uses=kw_driver,kw_watchdog_ops");
KW_EXPORT(watchdog_drv, kw_wdt_trial_hold);
#endif

#if KW_CFG_MODULES
KW_EXPORT_HEADER(watchdog, "kw/drivers/watchdog.h");
KW_EXPORT_RULE(watchdog, "const " KW_EXPORT_CODES " KW_WDT_ST_RUNNING KW_WDT_ST_RESET_CAUSE");
KW_EXPORT_THIN(watchdog, kw_wdt_start);
KW_EXPORT_THIN(watchdog, kw_wdt_feed);
KW_EXPORT_THIN(watchdog, kw_wdt_set_timeout);
KW_EXPORT_THIN(watchdog, kw_wdt_stop);
KW_EXPORT_THIN(watchdog, kw_wdt_get_timeout);
KW_EXPORT_THIN(watchdog, kw_wdt_time_left);
KW_EXPORT_THIN(watchdog, kw_wdt_status);
#if KW_CFG_WDT_SERVICE
KW_EXPORT(watchdog, kw_wdt_service_start);
KW_EXPORT(watchdog, kw_wdt_service_stop);
#endif
#endif
