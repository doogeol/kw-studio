/* Class core "watchdog": the feeder thread, and what the drivers ask about a trial start. The watchdog itself is reached by
 * one jump into its driver. */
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

/* `state` is under the lock; CHANGING belongs to the one who has set it. */
static struct {
    kw_thread_t  thread;
    kw_sem_t     wake;
    const struct kw_device *dev;
    uint32_t     ticks;             /* between two feeds */
    kw_atomic_t  run;               /* 0: the feeder ends */
    kw_spinlock_t lock;
    uint8_t      state;
} svc;

/* Moves the state on if it is `from`. Returns whether it was. */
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
     * but only one that ran before: so the start, which feeds, too, is repeated until it has succeeded once. */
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
    int r;

    if (kw_wdt_trial_hold())
        return KW_EPERM;
    if (dev == NULL || period_ms == 0u || period_ms > 0x7FFFFFFFu / KW_CFG_TICK_HZ)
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
    (void)step(CHANGING, r == KW_OK ? IDLE : RUNNING);      /* the caller may not block: it has to ask again */
    return r;
}
#endif

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers struct kw_watchdog_ops. */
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
