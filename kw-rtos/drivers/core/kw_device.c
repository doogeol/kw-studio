/* kw-rtos driver core: device life cycle, references, look-up, power
 * management, run-time binding of loadable drivers, what a module that goes
 * has left behind. */
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drv_os.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include <kw/kw_export.h>
#include <kw/linker.h>
#include "kw_core.h"

#if KW_CFG_DRIVER_MODEL

#if KW_DT_NUM_UNBOUND > 0 && !KW_CFG_DRIVER_MODULES
#error "the devicetree has devices for loadable drivers (MODULES), but KW_CFG_DRIVER_MODULES is 0"
#endif
/* A line is enabled on the interrupt core, and only core 0 runs while the early devices are probed: with another
 * interrupt core every early device that has a line would end as KW_DEV_FAILED. */
#if KW_CFG_IRQ_CORE != 0 && KW_DT_NUM_EARLY_DEVICES > 0
#error "KW_CFG_IRQ_CORE != 0: early devices are probed on the boot core, core 0, before another core runs, and their interrupt lines cannot be enabled on a core that is not running: use KW_CFG_IRQ_CORE=0 or have no early device"
#endif

#if KW_CFG_DRIVER_MODULES
/* Loadable drivers are compiled against these layouts. If one changes, change this line AND bump
 * SIG_VERSION in scripts/kwdt/binding.py: then every module built before is refused (KW_ENODEV). */
_Static_assert(sizeof(struct kw_driver) == 6u * sizeof(void *) && sizeof(struct kw_device) == 5u * sizeof(void *) &&
               offsetof(struct kw_device, api) == 0u && sizeof(struct kw_devstate) == 4u &&
               sizeof(struct kw_res) == 3u * sizeof(void *), "driver module ABI changed: bump SIG_VERSION");
/* No key covers these two: they lie in the configuration of a driver, and its binding id has only the names of their types. */
_Static_assert(offsetof(struct kw_res, base) == 0u && offsetof(struct kw_res, clk) == sizeof(void *) &&
               sizeof(struct kw_clk_ref) == 2u * sizeof(void *) && offsetof(struct kw_clk_ref, dev) == 0u &&
               offsetof(struct kw_clk_ref, id) == sizeof(void *), "driver module ABI changed: bump SIG_VERSION");
#endif

kw_spinlock_t kw_core_lock;

#if KW_DT_NUM_UNBOUND > 0
/* Called through pointers of other types. That is outside ISO C, and exact with the calling conventions of Arm, RISC-V
 * and the hosts: the arguments are ignored and the result is in the first register. */
static int api_none(void) { return KW_ENODEV; }
#define NONE4 (const void *)api_none, (const void *)api_none, (const void *)api_none, (const void *)api_none
const void *const kw_api_none[KW_API_NONE_OPS] = { NONE4, NONE4, NONE4, NONE4 };
#endif

#if KW_CFG_DRIVER_DEBUG
uint32_t kw_dev_unready_calls;
const struct kw_device *kw_dev_unready_last;

const void *kw_dev_api(const struct kw_device *dev)
{
    if (dev->state->state != KW_DEV_READY) {
        kw_dev_unready_calls++;
        kw_dev_unready_last = dev;
    }
    return dev->api;
}
#endif

#if KW_DT_NUM_DEVICES > 0
/* ---- references ------------------------------------------------------------ */
#if KW_CFG_MODULES
/* The references that modules hold, one entry each, under kw_core_lock: a program that is killed or a module that forgets
 * one must not keep the driver of the device loaded for ever. The owner is the module that contains the CALL, not the
 * calling thread: init() and exit() of a module run in the thread of the loader, its callbacks in threads and handlers of
 * the firmware. base: address of the block of the module, from kw_mod_base(); its two lowest bits, 0 in the address, are
 * marks. */
#define HOLD_ALARM 1u       /* the module has set the alarm of this device, which is of class "timer" */
#define HOLD_IDLE  2u       /* the reference is given back; because of the alarm the entry stays until kw_dev_purge() */
struct hold {
    const struct kw_device *dev;        /* NULL: free, base is 0 */
    uintptr_t base;
};
static struct hold kw_dev_holds[8];
#define HOLDS_END (kw_dev_holds + sizeof kw_dev_holds / sizeof kw_dev_holds[0])

/* The first entry { dev, base } becomes { dev2, base2 }. 0: there is none. { NULL, 0 } is a free entry. */
static int hold_change(const struct kw_device *dev, uintptr_t base, const struct kw_device *dev2, uintptr_t base2)
{
    struct hold *h;

    for (h = kw_dev_holds; h < HOLDS_END; h++)
        if (h->dev == dev && h->base == base) {
            h->dev = dev2;
            h->base = base2;
            return 1;
        }
    return 0;
}

/* The module takes a reference: its entry that waits because of an alarm is used again, else a free one. 0: none. */
static int hold_add(const struct kw_device *dev, uintptr_t base)
{
    return hold_change(dev, base | HOLD_ALARM | HOLD_IDLE, dev, base | HOLD_ALARM) || hold_change(NULL, 0u, dev, base);
}

/* It gives one back; the one with the alarm goes last. 0: the module holds no reference on this device. */
static int hold_drop(const struct kw_device *dev, uintptr_t base)
{
    return hold_change(dev, base, NULL, 0u) || hold_change(dev, base | HOLD_ALARM, dev, base | HOLD_ALARM | HOLD_IDLE);
}

int kw_dev_hold_mark(const struct kw_device *dev, const void *caller)
{
    uintptr_t base = (uintptr_t)kw_mod_base(caller);        /* 0, the firmware: it has no entry */
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int found = hold_change(dev, base | HOLD_ALARM, dev, base | HOLD_ALARM) || hold_change(dev, base, dev, base | HOLD_ALARM);

    kw_spin_unlock(&kw_core_lock, key);
    return found ? KW_OK : KW_ENOENT;
}
#else
#define hold_add(dev, base) 1
#define hold_drop(dev, base) 1
#endif

/* base: the module that takes or gives back the reference; 0: the firmware, whose references are only counted. */
static inline __attribute__((always_inline)) int ref_get(const struct kw_device *dev, uintptr_t base)
{
    struct kw_devstate *st = dev->state;
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int r = KW_OK;

    if (st->state != KW_DEV_READY)
        r = KW_ENODEV;
    else if (st->refs == 0xFFu)
        r = KW_EBUSY;
    else if (base != 0u && !hold_add(dev, base))
        r = KW_ENOMEM;
    else
        st->refs++;
    kw_spin_unlock(&kw_core_lock, key);
    return r;
}

static inline __attribute__((always_inline)) void ref_put(const struct kw_device *dev, uintptr_t base)
{
    struct kw_devstate *st = dev->state;
    uint32_t key = kw_spin_lock(&kw_core_lock);

    if (st->refs != 0u && (base == 0u || hold_drop(dev, base)))
        st->refs--;
    kw_spin_unlock(&kw_core_lock, key);
}

int kw_dev_get(const struct kw_device *dev) { return ref_get(dev, 0u); }
void kw_dev_put(const struct kw_device *dev) { ref_put(dev, 0u); }

#if KW_CFG_MODULES
int kw_dev_get_from(const struct kw_device *dev, const void *self)
{
    uintptr_t base = (uintptr_t)kw_mod_base(self);

    return base != 0u ? ref_get(dev, base) : KW_EINVAL;
}

void kw_dev_put_from(const struct kw_device *dev, const void *self)
{
    uintptr_t base = (uintptr_t)kw_mod_base(self);

    if (base != 0u)
        ref_put(dev, base);
}
#endif

/* ---- sequences ------------------------------------------------------------- */
/* One boot / register / unregister / suspend / resume sequence at a time.
 * Its holder is the only writer of every state byte.
 *
 * What one sequence has written reaches the next one, and what probe() has written reaches whoever finds the
 * device ready, although neither core_busy nor the state is stored under the lock: a full barrier stands between
 * the data and the store (core_leave(); irq_flag() in kw_core_lines_on()) and another one between the load, which
 * is made under the lock, and the use of the data. The second one, and that of irq_flag(), is the barrier with
 * which kw_spin_unlock() begins. */
static uint8_t core_busy;

#if KW_CFG_MODULES
/* The thread that runs a sequence owns this mutex from the store of core_busy to its clearing, both with interrupts masked:
 * kw_thread_scan_range() ends no thread that owns a mutex. A thread of a module, for example in kw_driver_register() with a
 * probe() that sleeps, goes behind the sequence and not inside it, where core_busy would stay for ever. Nobody waits for
 * the mutex: core_busy decides. */
static kw_mutex_t core_keep;        /* as kw_mutex_init() leaves it, but for the queue, which stays unused */
#endif

/* state and err have one writer, the sequence, and are stored without the lock; flags and refs
 * of the same word are written under kw_core_lock by any core. Like all C code for several
 * cores this needs a RAM that takes byte stores and leaves the neighbouring bytes alone. */
static void st_set(const struct kw_device *dev, uint32_t state)
{
    dev->state->state = (uint8_t)state;     /* on the way: the reason of the last failure stays until the end */
}

static void st_end(const struct kw_device *dev, uint32_t state, int err)
{
    dev->state->err = (int8_t)err;
    kw_smp_mb();                    /* who finds the device KW_DEV_FAILED finds the reason, too: kw_dev_error() */
    st_set(dev, state);
}

static int core_enter(void)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int busy = core_busy;

    if (!busy) {                    /* a loser must not touch the flag: the holder clears it without the lock */
        core_busy = 1;
#if KW_CFG_MODULES
        (void)kw_mutex_lock(&core_keep, KW_NO_WAIT);    /* free: core_leave() releases it before it clears the flag */
#endif
    }
    kw_spin_unlock(&kw_core_lock, key);
    return busy ? KW_EBUSY : KW_OK;
}

static void core_leave(void)
{
#if KW_CFG_MODULES
    uint32_t key = kw_irq_lock();

    (void)kw_mutex_unlock(&core_keep);      /* a thread that is to go does so when the interrupts are unmasked */
#endif
    kw_smp_mb();                    /* the next sequence sees everything this one has written. No test on a host has shown
                                     * what goes wrong without it: it stands here by the rule above */
    core_busy = 0;                  /* a single byte store; core_enter() reads it under the lock */
#if KW_CFG_MODULES
    kw_irq_unlock(key);
#endif
}

/* ---- probe and resume ------------------------------------------------------- */
static int deps_ready(uint32_t i)
{
#if KW_DT_NUM_DEPS > 0
    uint32_t k = i ? kw_dev_dep_end[i - 1u] : 0u;

    for (; k < kw_dev_dep_end[i]; k++)
        if (kw_devices[kw_dev_deps[k]]->state->state != KW_DEV_READY)
            return 0;
#else
    (void)i;
#endif
    return 1;
}

/* Run probe() or resume() of device i and switch its interrupt lines on.
 * Returns KW_OK, or the error: the device is then KW_DEV_FAILED and its
 * lines are off (they are off whenever this function is entered). */
static int start_one(uint32_t i, int (*fn)(const struct kw_device *dev))
{
    const struct kw_device *dev = kw_devices[i];
    uint32_t was = dev->state->state;
    int r = KW_ENODEV;              /* something it needs is not ready */

    if (deps_ready(i)) {
        st_set(dev, KW_DEV_STARTING);
        r = fn != NULL ? fn(dev) : KW_OK;
        if (r >= 0) {
            r = kw_core_lines_on(dev);
            if (r >= 0) {
                st_end(dev, KW_DEV_READY, 0);
                return KW_OK;
            }
            /* The controller refused a line after probe() had succeeded: nobody else would stop
             * what probe() started. (After resume() the device stays bound: remove() follows at
             * unregister, as after a failed resume().) */
            if (was != KW_DEV_SUSPENDED && dev->drv->remove != NULL)
                dev->drv->remove(dev);
        }
    }
    st_end(dev, KW_DEV_FAILED, r);
    return r;
}

int kw_dev_init(uint32_t phase)
{
    uint32_t i = phase ? KW_DT_NUM_EARLY_DEVICES : 0u;
    uint32_t end = phase ? KW_DT_NUM_DEVICES : KW_DT_NUM_EARLY_DEVICES;
    int failed = 0;
    int r = core_enter();

    if (r < 0)
        return r;
    for (; i < end; i++) {
        const struct kw_device *dev = kw_devices[i];
        const struct kw_driver *drv = dev->drv;

        if (drv == NULL || dev->state->state != KW_DEV_UNBOUND)
            continue;               /* waits for a loadable driver */
        r = start_one(i, drv->probe);
        if (r < 0 && r != KW_ENODEV)
            failed++;
    }
    core_leave();
    return failed;
}

/* ---- lookup ---------------------------------------------------------------- */
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id)
{
#if KW_DT_NUM_DEVNAMES > 0
    uint32_t i;

    for (i = 0; i < KW_DT_NUM_DEVNAMES; i++) {
        const char *a = kw_devnames[i].name;
        const char *b = name;

        while (*a != '\0' && *a == *b) {
            a++;
            b++;
        }
        if (*a == *b)
            return (class_id == 0u || kw_devname_class[i] == class_id) ? kw_devnames[i].dev : NULL;
    }
#else
    (void)name; (void)class_id;
#endif
    return NULL;
}

/* ---- power management ------------------------------------------------------ */
int kw_pm_suspend(void)
{
    uint32_t i, j;
    int r = core_enter();

    if (r < 0)
        return r;
    for (i = KW_DT_NUM_DEVICES; i-- > 0u; ) {
        const struct kw_device *dev = kw_devices[i];

        if (dev->state->state != KW_DEV_READY)
            continue;
#if KW_DT_HAS_DEV_CFLAGS
        if (kw_dev_cflags[i] & KW_DEV_CF_ALWAYS_ON)
            continue;
#endif
        st_set(dev, KW_DEV_STOPPING);       /* from now on the operations of the driver answer KW_ENODEV */
        if (dev->drv->suspend != NULL && (r = dev->drv->suspend(dev)) < 0) {
            st_set(dev, KW_DEV_READY);      /* it refused, so it is still fully working */
            /* Undo: everything behind i that was suspended comes back, providers first. */
            for (j = i + 1u; j < KW_DT_NUM_DEVICES; j++)
                if (kw_devices[j]->state->state == KW_DEV_SUSPENDED)
                    (void)start_one(j, kw_devices[j]->drv->resume);
            break;
        }
        kw_core_lines_off(dev);
        st_set(dev, KW_DEV_SUSPENDED);
        r = KW_OK;
    }
    core_leave();
    return r;
}

int kw_pm_resume(void)
{
    uint32_t i;
    int failed = 0;
    int r = core_enter();

    if (r < 0)
        return r;
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        if (kw_devices[i]->state->state == KW_DEV_SUSPENDED && start_one(i, kw_devices[i]->drv->resume) < 0)
            failed++;
    core_leave();
    return failed;
}

/* ---- loadable drivers ------------------------------------------------------ */
#if KW_CFG_DRIVER_MODULES && KW_DT_NUM_UNBOUND > 0
static uint32_t dev_index(const struct kw_device *dev)
{
    uint32_t i;

    for (i = 0; kw_devices[i] != dev; i++)
        ;
    return i;
}

/* Per device that waits for a loadable driver. Only a sequence writes it. */
static struct {
    kw_drv_mutex_t *lock;           /* the mutex in the part of the class, or NULL */
    uint16_t bytes;                 /* size of that part, at the start of the data; 0: there is none */
    uint8_t removed;                /* remove() has run, and the device still waits for the last user of `lock` */
} class_part[KW_DT_NUM_UNBOUND];

int kw_drv_class_part(const struct kw_device *dev, uint32_t bytes, kw_drv_mutex_t *lock)
{
    uint32_t u;

    for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
        if (kw_unbound[u].dev == dev) {
            if (class_part[u].bytes != 0u)
                return 0;           /* a thread may be about to use it */
            class_part[u].bytes = (uint16_t)bytes;
            class_part[u].lock = lock;
        }
    if (lock != NULL)
        kw_drv_mutex_init(lock);
    return 1;
}

/* The device waits for a driver again. */
static void detach(struct kw_device *dev)
{
    dev->api = kw_api_none;
    dev->drv = NULL;
}

/* 1 if the first n words of a table of function pointers are all non-NULL. n = 0, class none: 1 if there is no table. */
static int table_ok(const void *table, uint32_t n)
{
    void (*const *fn)(void) = (void (*const *)(void))table;
    uint32_t k;

    if ((table == NULL) != (n == 0u))
        return 0;
    for (k = 0; k < n; k++)
        if (fn[k] == NULL)
            return 0;
    return 1;
}

int kw_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    uint32_t u;
    uint32_t bound = 0;
    int active = 0;                 /* a device is bound to it since an earlier call */
    int err = KW_OK;                /* the first error */
    int r;

    if (drv == NULL || drv->probe == NULL)
        return KW_EINVAL;
    if ((r = core_enter()) < 0)
        return r;
    for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
        if (kw_unbound[u].dev->drv == drv)
            active = 1;
    for (u = 0; u < KW_DT_NUM_UNBOUND; u++) {
        struct kw_device *dev = kw_unbound[u].dev;
        uint32_t i;

        if (kw_unbound[u].compat != compat || dev->drv != NULL)
            continue;               /* not for this driver, or bound already */
        if (!table_ok(drv->api, kw_unbound[u].api_ops) || (drv->isr == NULL && kw_core_has_lines(dev))) {
            err = KW_EINVAL;
            break;
        }
        i = dev_index(dev);
        if (!deps_ready(i))
            continue;               /* stays unbound: load the driver of its provider first */
        /* What the last driver, or a failed probe(), has left goes; the part of the class stays. */
        if (kw_unbound[u].data_bytes != 0u)
            memset((uint8_t *)dev->data + class_part[u].bytes, 0, kw_unbound[u].data_bytes - class_part[u].bytes);
        if (drv->api != NULL)       /* class none has no table: the api of a device in RAM is never NULL */
            dev->api = drv->api;
        dev->drv = drv;
        r = start_one(i, drv->probe);
        if (r == KW_OK) {
            bound++;
        } else {
            /* KW_DEV_FAILED, its err says why; a later register tries again. The loader frees the driver next: a
             * class call, which does not ask for the state, must not find its table any more. */
            detach(dev);
            if (err == KW_OK)
                err = r;
        }
    }
    core_leave();
    if (bound != 0u)
        return KW_OK;
    return err != KW_OK ? err : (active ? KW_EEXIST : KW_ENODEV);
}

/* Is the device bound to a driver object that lies in [lo, hi)? */
static int bound_in(const struct kw_device *dev, uintptr_t lo, uintptr_t hi)
{
    return dev->drv != NULL && (uintptr_t)dev->drv >= lo && (uintptr_t)dev->drv < hi;
}

/* Threads take the lock of a class without a reference on the device. Behind remove() of the devices in [lo, hi): whoever
 * gets such a lock finds that the device is not ready, and leaves. KW_OK when nobody owns one or waits for one any more;
 * KW_EBUSY: somebody still does after KW_CFG_MOD_KILL_WAIT_MS. */
static int class_locks_idle(uintptr_t lo, uintptr_t hi)
{
    kw_tick_t start = kw_tick_get();
    uint32_t u;

    for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
        while (bound_in(kw_unbound[u].dev, lo, hi) && class_part[u].lock != NULL && !kw_mutex_idle(class_part[u].lock)) {
            if (kw_tick_get() - start >= KW_MS(KW_CFG_MOD_KILL_WAIT_MS) || kw_thread_sleep(1) == KW_EISR)
                return KW_EBUSY;
        }
    return KW_OK;
}

/* Unbind every device whose driver object lies in [lo, hi): all of them or
 * none. KW_OK, KW_ENODEV (there is no such device) or KW_EBUSY: nothing has
 * changed, or they are removed and KW_DEV_FAILED but still bound, because a
 * thread has the lock of a class: the next call goes on from there. */
static int unbind(uintptr_t lo, uintptr_t hi)
{
    uint32_t u, i, key;
    int found = 0;
    int busy = 0;
    int r;

    if ((r = core_enter()) < 0)
        return r;
#if KW_DT_NUM_DEPS > 0
    /* Does a device that is bound to a driver outside the range need one of
     * ours? Even a failed one counts: its remove() may still call its
     * provider. Devices cannot be bound or unbound now: this is the sequence. */
    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        uint32_t k = i ? kw_dev_dep_end[i - 1u] : 0u;

        if (kw_devices[i]->drv == NULL || bound_in(kw_devices[i], lo, hi))
            continue;
        for (; k < kw_dev_dep_end[i]; k++)
            if (bound_in(kw_devices[kw_dev_deps[k]], lo, hi))
                busy = 1;
    }
#else
    (void)i;
#endif
    /* Under the lock that guards the reference counts: every device of the
     * range is unused and either ready or failed, or nothing changes. */
    key = kw_spin_lock(&kw_core_lock);
    for (u = 0; u < KW_DT_NUM_UNBOUND; u++) {
        const struct kw_devstate *st = kw_unbound[u].dev->state;

        if (!bound_in(kw_unbound[u].dev, lo, hi))
            continue;
        found = 1;
        if ((st->state != KW_DEV_READY && st->state != KW_DEV_FAILED) || st->refs != 0u)
            busy = 1;
    }
    if (!busy)
        for (u = 0; u < KW_DT_NUM_UNBOUND; u++)
            if (bound_in(kw_unbound[u].dev, lo, hi))
                kw_unbound[u].dev->state->state = KW_DEV_STOPPING;
    kw_spin_unlock(&kw_core_lock, key);
    r = !found ? KW_ENODEV : busy ? KW_EBUSY : KW_OK;
    for (u = KW_DT_NUM_UNBOUND; r == KW_OK && u-- > 0u; ) {     /* last probed, first removed */
        struct kw_device *dev = kw_unbound[u].dev;

        if (!bound_in(dev, lo, hi) || class_part[u].removed)
            continue;
        /* Waits for a running handler. In a class with a lock a thread without a reference may still be blocked in
         * kw_drv_wait(): it sees that the lines are off and polls, and remove() waits for it at the lock. */
        kw_core_lines_off(dev);
        if (dev->drv->remove != NULL)
            dev->drv->remove(dev);
        class_part[u].removed = 1;
    }
    if (r == KW_OK) {
        r = class_locks_idle(lo, hi);
        for (u = 0; u < KW_DT_NUM_UNBOUND; u++) {
            struct kw_device *dev = kw_unbound[u].dev;

            if (!bound_in(dev, lo, hi))
                continue;
            if (r == KW_OK) {
                class_part[u].removed = 0;
                detach(dev);
            }
            st_end(dev, r == KW_OK ? KW_DEV_UNBOUND : KW_DEV_FAILED, r);
        }
    }
    core_leave();
    return r;
}

int kw_driver_unregister(const struct kw_driver *drv)
{
    return drv != NULL ? unbind((uintptr_t)drv, (uintptr_t)drv + 1u) : KW_EINVAL;
}

int kw_driver_unregister_range(const void *lo, const void *hi)
{
    int r = unbind((uintptr_t)lo, (uintptr_t)hi);

    return r == KW_ENODEV ? KW_OK : r;
}
#endif

/* ---- a module that goes ---------------------------------------------------- */
#if KW_CFG_MODULES
/* What the classes that keep callbacks have for the purge, each in the core of its class whenever KW_CFG_MODULES is 1 (class
 * i2c: and the target role, or the map, is on). The driver core includes no header of a class. The first cancels the alarm of a
 * timer device and waits for a callback that is running; the others cancel what they have in [lo, hi) and return its number. */
int kw_hwtimer_cancel_alarm(const struct kw_device *dev);
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi);

uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t n = 0;
#if KW_DT_CLASS_TIMER > 0
    struct hold *h;

    if (core_enter() < 0)               /* inside the sequence no device changes its state or loses its driver */
        return 1u;                      /* somebody else's runs: ask again */
    for (h = kw_dev_holds; h < HOLDS_END; h++) {
        uint32_t state, key = kw_spin_lock(&kw_core_lock);
        const struct kw_device *dev = (h->base & HOLD_ALARM) && h->base - lo < hi - lo ? h->dev : NULL;

        /* The mark goes before the alarm: one that the module sets from now on marks the entry again. In a device that
         * is suspended nothing can be cancelled, and the alarm would come after the resume: the mark stays. */
        if (dev != NULL && kw_dev_state(dev) != KW_DEV_SUSPENDED)
            h->base &= ~(uintptr_t)HOLD_ALARM;
        kw_spin_unlock(&kw_core_lock, key);
        if (dev == NULL)
            continue;
        state = kw_dev_state(dev);
        if (state == KW_DEV_READY)                                  /* else its registers may have no clock */
            (void)kw_hwtimer_cancel_alarm(dev);
        n += state == KW_DEV_READY || state == KW_DEV_SUSPENDED;    /* else it has failed or lost its driver: silent */
    }
    core_leave();
#endif
#if KW_DT_CLASS_SERIAL > 0
    n += kw_serial_purge(lo, hi);
#endif
#if KW_DT_CLASS_I2C > 0 && KW_CFG_I2C_TARGET
#if KW_CFG_I2C_MAP
    n += kw_i2c_map_purge(lo, hi);                  /* first: a port calls the target functions itself */
#endif
    n += kw_i2c_target_purge(lo, hi);
#endif
#if KW_DT_CLASS_DMA > 0
    n += kw_dma_purge(lo, hi);
#endif
    (void)lo; (void)hi;
    return n;
}

uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);
    uint32_t n = 0;
    struct hold *h;

    for (h = kw_dev_holds; h < HOLDS_END; h++) {
        if (h->base - lo >= hi - lo)                    /* not in the range; the base of a free entry is 0 */
            continue;
        if (!(h->base & HOLD_IDLE)) {
            h->dev->state->refs--;
            n++;
        }
        h->dev = NULL;
        h->base = 0u;
    }
    kw_spin_unlock(&kw_core_lock, key);
    return n;
}
#endif

#else /* KW_DT_NUM_DEVICES == 0 */
/* ---- a board without devices ------------------------------------------------ */
/* No device can be found, so nothing above is ever reached with one. */
int kw_dev_init(uint32_t phase) { (void)phase; return 0; }
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id) { (void)name; (void)class_id; return NULL; }
int kw_dev_get(const struct kw_device *dev) { (void)dev; return KW_ENODEV; }
void kw_dev_put(const struct kw_device *dev) { (void)dev; }
int kw_pm_suspend(void) { return KW_OK; }
int kw_pm_resume(void) { return 0; }
#if KW_CFG_MODULES
int kw_dev_get_from(const struct kw_device *dev, const void *self) { (void)dev; (void)self; return KW_ENODEV; }
void kw_dev_put_from(const struct kw_device *dev, const void *self) { (void)dev; (void)self; }
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }
#endif
#endif /* KW_DT_NUM_DEVICES */

#if KW_CFG_DRIVER_MODULES && KW_DT_NUM_UNBOUND == 0
/* No device of this board waits for a loadable driver. */
int kw_drv_class_part(const struct kw_device *dev, uint32_t bytes, kw_drv_mutex_t *lock)
{
    (void)dev; (void)bytes;
    if (lock != NULL)
        kw_drv_mutex_init(lock);
    return 1;
}
int kw_driver_register(const struct kw_driver *drv, uint32_t compat) { (void)drv; (void)compat; return KW_ENODEV; }
int kw_driver_unregister(const struct kw_driver *drv) { (void)drv; return KW_ENODEV; }
int kw_driver_unregister_range(const void *lo, const void *hi) { (void)lo; (void)hi; return KW_OK; }
#endif

/* ---- exports for loadable modules ------------------------------------------------------------------ */
KW_EXPORT_HEADER(device, "kw/device.h");
KW_EXPORT_RULE(device, "const " KW_EXPORT_CODES
               " KW_DEV_UNBOUND KW_DEV_STARTING KW_DEV_READY KW_DEV_STOPPING KW_DEV_SUSPENDED KW_DEV_FAILED");
KW_EXPORT_RULE(device, "nofollow kw_driver kw_devstate");   /* no module reads them: the state through the functions below */
/* A device in a structure, the bus of an exchange for example, is only handed on: to a function that takes a device, whose key
 * covers the layout. */
KW_EXPORT_RULE(device, "nofollow kw_device");
#if KW_CFG_MODULES
KW_EXPORT_THIN(device, kw_dev_state);
KW_EXPORT_THIN(device, kw_dev_is_ready);
KW_EXPORT_THIN(device, kw_dev_error);
KW_EXPORT(device, kw_dev_get_from);                         /* kw_dev_get() and kw_dev_put() of a module */
KW_EXPORT(device, kw_dev_put_from);
#endif
KW_EXPORT(device, kw_dev_find_class);
#if KW_CFG_DRIVER_MODULES
KW_EXPORT(device_drv, kw_driver_register);
KW_EXPORT(device_drv, kw_driver_unregister);
#endif
#endif /* KW_CFG_DRIVER_MODEL */
