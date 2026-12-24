/* kw-rtos driver core: device life cycle, file operations, look-up, power
 * management, run-time binding of loadable drivers. */
#include "devicetree_generated.h"
#include "kw/kw_arch.h"
#include "kw/kw_atomic.h"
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
_Static_assert(sizeof(struct kw_driver) == 13u * sizeof(void *) && sizeof(struct kw_device) == 4u * sizeof(void *) &&
               sizeof(struct kw_devstate) == 4u && offsetof(struct kw_ofile, priv) == 2u * sizeof(void *) &&
               offsetof(struct kw_ofile, flags) == 3u * sizeof(void *) && sizeof(struct kw_res) == 3u * sizeof(void *),
               "driver module ABI changed: bump SIG_VERSION");
#endif

kw_spinlock_t kw_core_lock;

/* ---- references ------------------------------------------------------------ */
int kw_dev_get(const struct kw_device *dev)
{
    struct kw_devstate *st = dev->state;
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int r = KW_OK;

    if (st->state != KW_DEV_READY)
        r = KW_ENODEV;
    else if (st->refs == 0xFFu)
        r = KW_EBUSY;
    else
        st->refs++;
    kw_spin_unlock(&kw_core_lock, key);
    return r;
}

void kw_dev_put(const struct kw_device *dev)
{
    struct kw_devstate *st = dev->state;
    uint32_t key = kw_spin_lock(&kw_core_lock);

    if (st->refs != 0u)
        st->refs--;
    kw_spin_unlock(&kw_core_lock, key);
}

/* ---- file operations ------------------------------------------------------- */
int kw_dev_open(const struct kw_device *dev, struct kw_ofile *f, uint32_t flags)
{
    int r;

    if (f == NULL)
        return KW_EINVAL;
    f->dev = NULL;                  /* whatever fails from here on leaves a closed file */
    if (dev == NULL)
        return KW_EINVAL;
    if ((r = kw_dev_get(dev)) < 0)
        return r;
    /* refs > 0 from here on: the driver cannot be unregistered, so drv stays valid. */
    f->dev = dev;
    f->pos = 0;
    f->priv = NULL;
    f->flags = (uint16_t)flags;
    r = dev->drv->open(f);
    if (r < 0) {
        f->dev = NULL;
        kw_dev_put(dev);
        return r;
    }
    return KW_OK;
}

int kw_dev_close(struct kw_ofile *f)
{
    const struct kw_device *dev;
    int r;

    if (f == NULL || (dev = f->dev) == NULL)
        return KW_EINVAL;
    r = dev->drv->close(f);
    f->dev = NULL;                  /* closed even if the driver reported an error */
    kw_dev_put(dev);
    return r;
}

/* KW_OK if the file is open and its device can do I/O now. */
static int file_ok(const struct kw_ofile *f)
{
    if (f == NULL || f->dev == NULL)
        return KW_EINVAL;
    return f->dev->state->state == KW_DEV_READY ? KW_OK : KW_ENODEV;
}

int kw_dev_read(struct kw_ofile *f, void *buf, uint32_t len)
{
    int r = file_ok(f);

    return r < 0 ? r : f->dev->drv->read(f, buf, len);
}

int kw_dev_write(struct kw_ofile *f, const void *buf, uint32_t len)
{
    int r = file_ok(f);

    return r < 0 ? r : f->dev->drv->write(f, buf, len);
}

int kw_dev_ioctl(struct kw_ofile *f, uint32_t cmd, void *arg)
{
    int r = file_ok(f);

    return r < 0 ? r : f->dev->drv->ioctl(f, cmd, arg);
}

int kw_drv_init_ok(void) { return KW_OK; }
int kw_drv_open_ok(struct kw_ofile *f) { (void)f; return KW_OK; }
int kw_drv_read_nosup(struct kw_ofile *f, void *buf, uint32_t len) { (void)f; (void)buf; (void)len; return KW_ENOTSUP; }
int kw_drv_write_nosup(struct kw_ofile *f, const void *buf, uint32_t len) { (void)f; (void)buf; (void)len; return KW_ENOTSUP; }
int kw_drv_ioctl_nosup(struct kw_ofile *f, uint32_t cmd, void *arg) { (void)f; (void)cmd; (void)arg; return KW_ENOTSUP; }

#if KW_CFG_DRIVER_DEBUG
uint32_t kw_dev_unready_calls;
const struct kw_device *kw_dev_unready_last;

const void *kw_dev_class_ops(const struct kw_device *dev)
{
    if (dev->state->state != KW_DEV_READY) {
        kw_dev_unready_calls++;
        kw_dev_unready_last = dev;
    }
    return dev->drv->class_ops;
}
#endif

#if KW_DT_NUM_DEVICES > 0
/* One boot / register / unregister / suspend / resume sequence at a time.
 * Its holder is the only writer of every state byte.
 *
 * What one sequence has written reaches the next one, and what probe() has written reaches whoever finds the
 * device ready, although neither core_busy nor the state is stored under the lock: a full barrier stands between
 * the data and the store (core_leave(); irq_flag() in kw_core_lines_on()) and another one between the load, which
 * is made under the lock, and the use of the data. The second one, and that of irq_flag(), is the barrier with
 * which kw_spin_unlock() begins. */
static uint8_t core_busy;

/* state and err have one writer, the sequence, and are stored without the lock; flags and refs
 * of the same word are written under kw_core_lock by any core. Like all C code for several
 * cores this needs a RAM that takes byte stores and leaves the neighbouring bytes alone. */
static void st_set(const struct kw_device *dev, uint32_t state, int err)
{
    dev->state->state = (uint8_t)state;
    dev->state->err = (int8_t)err;
}

static int core_enter(void)
{
    uint32_t key = kw_spin_lock(&kw_core_lock);
    int busy = core_busy;

    if (!busy)                      /* a loser must not touch the flag: the holder clears it without the lock */
        core_busy = 1;
    kw_spin_unlock(&kw_core_lock, key);
    return busy ? KW_EBUSY : KW_OK;
}

static void core_leave(void)
{
    kw_smp_mb();                    /* the next sequence sees everything this one has written */
    core_busy = 0;                  /* a single byte store; core_enter() reads it under the lock */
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
        st_set(dev, KW_DEV_STARTING, 0);
        r = fn != NULL ? fn(dev) : KW_OK;
        if (r >= 0) {
            r = kw_core_lines_on(dev);
            if (r >= 0) {
                st_set(dev, KW_DEV_READY, 0);
                return KW_OK;
            }
            /* The controller refused a line after probe() had succeeded: nobody else would stop
             * what probe() started. (After resume() the device stays bound: remove() follows at
             * unregister, as after a failed resume().) */
            if (was != KW_DEV_SUSPENDED && dev->drv->remove != NULL)
                dev->drv->remove(dev);
        }
    }
    st_set(dev, KW_DEV_FAILED, r);
    return r;
}

int kw_dev_init(uint32_t phase)
{
    uint32_t i = phase ? KW_DT_NUM_EARLY_DEVICES : 0u;
    uint32_t end = phase ? KW_DT_NUM_DEVICES : KW_DT_NUM_EARLY_DEVICES;
    uint32_t j;
    int failed = 0;
    int r = core_enter();

    if (r < 0)
        return r;
    for (; i < end; i++) {
        const struct kw_device *dev = kw_devices[i];
        const struct kw_driver *drv = dev->drv;

        if (drv == NULL || dev->state->state != KW_DEV_UNBOUND)
            continue;               /* waits for a loadable driver, or its driver failed */
        for (j = 0; j < i && kw_devices[j]->drv != drv; j++)
            ;
        if (j == i && (r = drv->init()) < 0) {
            /* First device of this driver: the driver itself failed. */
            for (j = i; j < KW_DT_NUM_DEVICES; j++)
                if (kw_devices[j]->drv == drv)
                    st_set(kw_devices[j], KW_DEV_FAILED, r);
            failed++;
            continue;
        }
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
        st_set(dev, KW_DEV_STOPPING, 0);    /* from now on file operations get KW_ENODEV */
        if (dev->drv->suspend != NULL && (r = dev->drv->suspend(dev)) < 0) {
            st_set(dev, KW_DEV_READY, 0);   /* it refused, so it is still fully working */
            /* Undo: everything behind i that was suspended comes back, providers first. */
            for (j = i + 1u; j < KW_DT_NUM_DEVICES; j++)
                if (kw_devices[j]->state->state == KW_DEV_SUSPENDED)
                    (void)start_one(j, kw_devices[j]->drv->resume);
            break;
        }
        kw_core_lines_off(dev);
        st_set(dev, KW_DEV_SUSPENDED, 0);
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

/* 1 if the first n words of a table of function pointers are all non-NULL. */
static int table_ok(const void *table, uint32_t n)
{
    void (*const *fn)(void) = (void (*const *)(void))table;
    uint32_t k;

    if (n != 0u && table == NULL)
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
    int active = 0;                 /* a device is bound to it since an earlier call: init() has run */
    int inited = 0;                 /* init() was called here */
    int err = KW_OK;                /* the first error */
    int r;

    if (drv == NULL || !table_ok(drv, 6u))      /* init, open, close, read, write, ioctl */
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
        if (!table_ok(drv->class_ops, kw_unbound[u].class_ops)) {
            err = KW_EINVAL;
            break;
        }
        i = dev_index(dev);
        if (!deps_ready(i))
            continue;               /* stays unbound: load the driver of its provider first */
        if (!active && !inited) {
            if ((r = drv->init()) < 0) {
                err = r;
                break;
            }
            inited = 1;
        }
        dev->drv = drv;
        r = start_one(i, drv->probe);
        if (r == KW_OK) {
            bound++;
        } else {
            dev->drv = NULL;        /* KW_DEV_FAILED, its err says why; a later register tries again */
            if (err == KW_OK)
                err = r;
        }
    }
    if (bound == 0u && inited && drv->exit != NULL)
        drv->exit();                /* nothing is bound to it: undo init() */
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

/* Unbind every device whose driver object lies in [lo, hi): all of them or
 * none. KW_OK, KW_ENODEV (there is no such device) or KW_EBUSY. */
static int unbind(uintptr_t lo, uintptr_t hi)
{
    uint32_t u, v, i, key;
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
        const struct kw_driver *drv = dev->drv;

        if (!bound_in(dev, lo, hi))
            continue;
        kw_core_lines_off(dev);                     /* waits for a running handler */
        if (drv->remove != NULL)
            drv->remove(dev);
        dev->drv = NULL;
        st_set(dev, KW_DEV_UNBOUND, 0);
        for (v = 0; v < KW_DT_NUM_UNBOUND && kw_unbound[v].dev->drv != drv; v++)
            ;
        if (v == KW_DT_NUM_UNBOUND && drv->exit != NULL)
            drv->exit();                            /* that was its last device */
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

#else /* KW_DT_NUM_DEVICES == 0 */
/* ---- a board without devices ------------------------------------------------ */
/* No device can be found, so nothing above is ever reached with one. */
int kw_dev_init(uint32_t phase) { (void)phase; return 0; }
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id) { (void)name; (void)class_id; return NULL; }
int kw_pm_suspend(void) { return KW_OK; }
int kw_pm_resume(void) { return 0; }
#endif /* KW_DT_NUM_DEVICES */

#if KW_CFG_DRIVER_MODULES && KW_DT_NUM_UNBOUND == 0
/* No device of this board waits for a loadable driver. */
int kw_driver_register(const struct kw_driver *drv, uint32_t compat) { (void)drv; (void)compat; return KW_ENODEV; }
int kw_driver_unregister(const struct kw_driver *drv) { (void)drv; return KW_ENODEV; }
int kw_driver_unregister_range(const void *lo, const void *hi) { (void)lo; (void)hi; return KW_OK; }
#endif

#endif /* KW_CFG_DRIVER_MODEL */
