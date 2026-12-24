/* Host test: the driver core used from several host threads at once, on plain host locks. There is no kernel: this file
 * brings the kernel calls that the core and the drivers make, and an "interrupt core", a thread that takes the
 * interrupts of the simulated bus. What must hold whatever the threads do:
 *
 *   sequences   two of them at once: one gets KW_EBUSY, and the core is not left "busy" for ever
 *   module      a driver comes and goes while its device is referenced, called and interrupts: after
 *               kw_driver_unregister_range() has returned KW_OK nothing calls into it any more, and nothing reads its table
 *   power       operations and references against suspend, resume, load and unload: no operation finds the device
 *               without power, no handler runs for a device that is suspended or gone, a reference can always be given back
 *   error       a device that is found failed has its reason, also while it is tried again
 *   provider    a device and the device that it needs, whose drivers come and go independently: the provider is there
 *               from the consumer's probe() to the end of its remove()
 *
 * Every part has a fixed amount of work. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <kw/kw.h>
#include <kw/kw_atomic.h>
#include <kw/device.h>
#include "devicetree_generated.h"
#include <kw/dtcfg/rtbad.h>
#include <kw/dtcfg/rtmod.h>
#include "regtest.h"
#include "regtest_model.h"
#include "kw_sim_bus.h"

#define SEQUENCES 200000                /* per thread */
#define LOADS     2000
#define ERRORS    20000                 /* rounds: a device fails twice, then works */
#define ROUNDS    1000                  /* of suspend and resume */

static int checks, failures;            /* main thread only: the others count what is wrong in a variable of their part */
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static int  get(const int *p)       { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v)      { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static void count(int *p)           { (void)__atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }

/* ---- the kernel calls of the core and of the drivers, on host threads ---------------------------------- */
uint32_t kw_spin_lock(kw_spinlock_t *l)
{
    static _Thread_local uint32_t turn;

    if ((++turn & 7u) == 0u)            /* what stands between two critical sections takes longer now and then */
        sched_yield();
    while (__atomic_exchange_n(&l->locked, 1u, __ATOMIC_SEQ_CST))
        sched_yield();
    return 0;
}
void kw_spin_unlock(kw_spinlock_t *l, uint32_t key)
{
    (void)key;
    kw_smp_mb();                        /* as in the kernel: the core relies on a full barrier here */
    __atomic_store_n(&l->locked, 0u, __ATOMIC_RELAXED);
}
uint32_t kw_irq_lock(void) { return 0; }
void kw_irq_unlock(uint32_t key) { (void)key; }
int kw_is_in_isr(void) { return 0; }
uint32_t kw_cores_online(void) { return 0; }        /* so every wait polls */
uint32_t kw_core_id(void) { return 0; }
kw_thread_t *kw_thread_self(void) { return NULL; }
kw_tick_t kw_tick_get(void) { return 0; }
int kw_thread_sleep(uint32_t ticks) { (void)ticks; return KW_EISR; }
int kw_thread_notify(kw_thread_t *t, uint32_t bits) { (void)t; (void)bits; return KW_OK; }
int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out)
{
    (void)mask; (void)timeout; (void)out;
    return KW_EISR;
}
void kw_mutex_init(kw_mutex_t *m) { m->lock.locked = 0; }
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout)
{
    if (timeout == KW_NO_WAIT)
        return __atomic_exchange_n(&m->lock.locked, 1u, __ATOMIC_SEQ_CST) ? KW_EAGAIN : KW_OK;
    (void)kw_spin_lock(&m->lock);
    return KW_OK;
}
int kw_mutex_unlock(kw_mutex_t *m) { kw_spin_unlock(&m->lock, 0); return KW_OK; }
int kw_mutex_idle(kw_mutex_t *m) { return __atomic_load_n(&m->lock.locked, __ATOMIC_SEQ_CST) == 0u; }
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware */

/* ---- the interrupt core --------------------------------------------------------------------------------- */
/* The device never stops asking for service: its line is latched again before every look. The simulated controller
 * takes the last handler for running until it is asked again, so this thread never pauses inside the loop. */
static int irq_stop;
static void *interrupt_core(void *arg)
{
    const uint32_t *line = arg;
    int n;

    while (!get(&irq_stop)) {
        kw_sim_irq_raise(*line);
        while ((n = kw_sim_irq_next()) >= 0)
            kw_irq_dispatch((uint32_t)n);
        sched_yield();
    }
    return NULL;
}

/* ---- 1: two sequences at the same time -------------------------------------------------------------------- */
static int go;
struct seq { int won, wrong; };
static void *sequences(void *arg)
{
    struct seq *s = arg;
    int i, r;

    while (!get(&go))
        sched_yield();
    for (i = 0; i < SEQUENCES; i++) {
        r = kw_pm_resume();             /* nothing is suspended: an empty sequence */
        s->won += r == 0;
        s->wrong += r != 0 && r != KW_EBUSY;
    }
    return NULL;
}

static void test_sequences(void)
{
    static struct seq s[2];
    pthread_t t[2];
    int i;

    for (i = 0; i < 2; i++)
        CHECK(pthread_create(&t[i], NULL, sequences, &s[i]) == 0);
    set(&go, 1);
    for (i = 0; i < 2; i++)
        pthread_join(t[i], NULL);
    set(&go, 0);
    printf("sequences: %d and %d of %d won\n", s[0].won, s[1].won, SEQUENCES);
    CHECK(s[0].wrong == 0 && s[1].wrong == 0 && s[0].won > 0 && s[1].won > 0);
    CHECK(kw_pm_resume() == 0);         /* not KW_EBUSY for ever */
}

/* ---- 2: a module comes and goes while its device is used ----------------------------------------------------- */
static struct { struct kw_driver drv; struct kw_test_ops api; } image;   /* of the "module": overwritten after every unload */
static int loaded;                      /* 1 from before the load until the unload has returned */
static int bad_calls, isr_calls;

/* Every callback of the module begins and ends inside the time in which the module is loaded. */
static int in_module(void)
{
    if (!get(&loaded))
        count(&bad_calls);
    sched_yield();
    if (!get(&loaded))
        count(&bad_calls);
    return KW_OK;
}
static int mod_probe(const struct kw_device *dev) { (void)dev; return in_module(); }
static int mod_get(const struct kw_device *dev, void *buf, uint32_t words) { (void)dev; (void)buf; (void)words; return in_module(); }
static int mod_isr(const struct kw_device *dev) { (void)dev; count(&isr_calls); (void)in_module(); return 1; }
static int mod_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    (void)dev; (void)ctrl; (void)timeout_us;
    return in_module();
}

/* A reference around one class call or around two; now and then nobody uses the device, so that the module can go. */
static void *module_user(void *arg)
{
    int *used = arg, r;
    uint32_t w;

    while (get(&go)) {
        r = kw_dev_get(&kw_dev_dyn0);
        if (r == KW_OK) {
            if (kw_test_run(&kw_dev_dyn0, 0, 0) != KW_OK)
                count(&bad_calls);
            if (!(*used & 1) && kw_test_get(&kw_dev_dyn0, &w, 1) != KW_OK)
                count(&bad_calls);
            kw_dev_put(&kw_dev_dyn0);
        }
        if (r == KW_OK && (++*used & 3) == 0)
            usleep(20);
        else if (r != KW_OK && r != KW_ENODEV)
            count(&bad_calls);
    }
    return NULL;
}

static void test_module(void)
{
    static uint32_t line = KW_DT_DYN0_IRQ;
    static int used[3] = { 0, 1, 0 };
    pthread_t t[3], irq;
    int i, r = KW_OK, busy = 0, loads = 0, tries;

    CHECK(kw_irq_spurious == 0);
    set(&go, 1);
    set(&irq_stop, 0);
    CHECK(pthread_create(&irq, NULL, interrupt_core, &line) == 0);
    for (i = 0; i < 3; i++)
        CHECK(pthread_create(&t[i], NULL, module_user, &used[i]) == 0);
    for (i = 0; i < LOADS && r == KW_OK; i++) {
        image.api = (struct kw_test_ops){ .run = mod_run, .get = mod_get };
        image.drv = (struct kw_driver){ .isr = mod_isr, .probe = mod_probe, .api = &image.api };
        set(&loaded, 1);
        if ((r = kw_driver_register(&image.drv, KW_DT_COMPAT_RTMOD)) != KW_OK)
            break;
        loads++;
        sched_yield();
        for (tries = 0; (r = kw_driver_unregister_range(&image, &image + 1)) == KW_EBUSY && tries < 1000000; tries++)
            if (++busy % 64 == 0)
                sched_yield();
        if (r != KW_OK)                 /* a reference that nobody holds: the device is never free again */
            break;
        set(&loaded, 0);
        memset(&image, 0xA5, sizeof image);     /* its memory belongs to somebody else now */
    }
    set(&go, 0);
    for (i = 0; i < 3; i++)
        pthread_join(t[i], NULL);
    set(&irq_stop, 1);
    pthread_join(irq, NULL);
    printf("module: %d loads, %d refused unloads, %d uses, %d interrupts\n", loads, busy, used[0] + used[1] + used[2],
           isr_calls);
    CHECK(r == KW_OK && loads == LOADS && bad_calls == 0);
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_dyn0.state->refs == 0);
    CHECK(kw_dev_dyn0.state->flags == 0 && kw_dev_dyn0.drv == NULL);
    CHECK(kw_dev_dyn0.api == kw_api_none && kw_test_run(&kw_dev_dyn0, 0, 0) == KW_ENODEV);
    CHECK(busy > 0 && used[0] + used[1] + used[2] > 100 && isr_calls > 100);    /* else the run has shown nothing */
    CHECK(kw_irq_spurious == 0);        /* no interrupt came for a device without a driver */
}

/* ---- the reason of a failure ----------------------------------------------------------------------------------- */
static int unexplained, explained;      /* times the reader has found the device failed, without and with the error */
static int round_no;

static int no_probe(const struct kw_device *dev) { (void)dev; return KW_EIO; }

static void *asker(void *arg)
{
    int n, err;

    (void)arg;
    while (get(&go)) {
        n = get(&round_no);
        if (kw_dev_state(&kw_dev_dyn0) != KW_DEV_FAILED)
            continue;
        err = kw_dev_error(&kw_dev_dyn0);
        if (err == KW_EIO)
            count(&explained);
        else if (kw_dev_state(&kw_dev_dyn0) == KW_DEV_FAILED && get(&round_no) == n)
            count(&unexplained);        /* failed all the time: no success has cleared the error meanwhile */
    }
    return NULL;
}

/* A device fails twice and then works, again and again, and another core asks why it has failed: the error is there from
 * the first moment, and stays while the device is tried once more. */
static void test_error(void)
{
    static const struct kw_test_ops api = { .run = mod_run, .get = mod_get };
    static const struct kw_driver drv = { .isr = mod_isr, .probe = no_probe, .api = &api }, good = { .isr = mod_isr, .probe = mod_probe, .api = &api };
    pthread_t t;
    int i, wrong = 0;

    set(&go, 1);
    set(&loaded, 1);
    CHECK(pthread_create(&t, NULL, asker, NULL) == 0);
    for (i = 0; i < ERRORS || (get(&explained) < 1000 && i < 100 * ERRORS); i++) {
        set(&round_no, i);
        wrong += kw_driver_register(&drv, KW_DT_COMPAT_RTMOD) != KW_EIO;
        wrong += kw_driver_register(&drv, KW_DT_COMPAT_RTMOD) != KW_EIO;
        wrong += kw_driver_register(&good, KW_DT_COMPAT_RTMOD) != KW_OK || kw_dev_error(&kw_dev_dyn0) != 0;
        wrong += kw_driver_unregister(&good) != KW_OK;
    }
    set(&go, 0);
    pthread_join(t, NULL);
    printf("error: %d rounds, asked for %d times, %d times without an answer\n", i, explained, unexplained);
    CHECK(wrong == 0 && unexplained == 0 && explained >= 1000);
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_error(&kw_dev_dyn0) == 0);
    set(&loaded, 0);
}

/* ---- 3: operations and references against suspend, resume, load and unload ----------------------------------- */
static kw_drv_mutex_t hw_lock;
static int hw_on;                       /* the device has power: written by the callbacks, read by operations */
static int no_power, stray_irqs, ops_done, wrong_result;

static int pw_up(const struct kw_device *dev)
{
    if (dev == &kw_dev_dyn0)
        set(&hw_on, 1);
    return KW_OK;
}
static int pw_suspend(const struct kw_device *dev)      /* takes the lock, so it waits for an operation in flight */
{
    if (dev != &kw_dev_dyn0)
        return KW_OK;
    if (kw_drv_mutex_lock(&hw_lock) != KW_OK)
        return KW_EIO;
    set(&hw_on, 0);
    kw_drv_mutex_unlock(&hw_lock);
    return KW_OK;
}
static void pw_remove(const struct kw_device *dev) { (void)pw_suspend(dev); }
static int pw_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    int r = KW_OK;

    (void)ctrl; (void)timeout_us;
    if (kw_drv_mutex_lock(&hw_lock) != KW_OK)
        return KW_EIO;
    if (!kw_dev_is_ready(dev)) {
        r = KW_ENODEV;
    } else {
        no_power += !get(&hw_on);       /* under the lock */
        sched_yield();
        no_power += !get(&hw_on);
        ops_done++;
    }
    kw_drv_mutex_unlock(&hw_lock);
    return r;
}
/* The lines are on from the end of probe() or resume() to the end of suspend() or the start of remove(). */
static int pw_isr(const struct kw_device *dev)
{
    uint32_t s = kw_dev_state(dev);

    if (s == KW_DEV_SUSPENDED || s == KW_DEV_UNBOUND || s == KW_DEV_FAILED || !(dev->state->flags & KW_DEV_F_IRQ))
        count(&stray_irqs);
    return 1;
}
static const struct kw_test_ops pw_ops = { .run = pw_run };
static const struct kw_driver pw_drv = {
    .isr = pw_isr, .probe = pw_up, .remove = pw_remove, .suspend = pw_suspend, .resume = pw_up, .api = &pw_ops,
};

/* Holds a reference for a few operations: the device may be suspended and resumed meanwhile, and the reference is given
 * back in any state. */
static void *holder(void *arg)
{
    int *used = arg, i, r;

    while (get(&go)) {
        r = kw_dev_get(&kw_dev_dyn0);
        if (r == KW_OK) {
            for (i = 0; i < 3; i++) {
                r = kw_test_run(&kw_dev_dyn0, 0, 0);
                if (r != KW_OK && r != KW_ENODEV)
                    count(&wrong_result);
                sched_yield();
            }
            kw_dev_put(&kw_dev_dyn0);
            if ((++*used & 3) == 0)
                usleep(20);
        } else if (r != KW_ENODEV) {
            count(&wrong_result);
        }
    }
    return NULL;
}

/* Loads and unloads the driver in competition with the power management. */
static void *loader(void *arg)
{
    int *loads = arg, r;

    while (get(&go)) {
        r = kw_driver_register(&pw_drv, KW_DT_COMPAT_RTMOD);
        *loads += r == KW_OK;
        if (r != KW_OK && r != KW_EBUSY && r != KW_EEXIST)
            count(&wrong_result);
        usleep(50);
        r = kw_driver_unregister(&pw_drv);
        if (r != KW_OK && r != KW_EBUSY && r != KW_ENODEV)
            count(&wrong_result);
    }
    return NULL;
}

static void test_power(void)
{
    static uint32_t line = KW_DT_DYN0_IRQ;
    static int used[2], loads;
    pthread_t t[3], irq;
    int i, r, suspended = 0, busy = 0, failed = 0;

    kw_drv_mutex_init(&hw_lock);
    set(&go, 1);
    set(&irq_stop, 0);
    CHECK(pthread_create(&irq, NULL, interrupt_core, &line) == 0);
    for (i = 0; i < 2; i++)
        CHECK(pthread_create(&t[i], NULL, holder, &used[i]) == 0);
    CHECK(pthread_create(&t[2], NULL, loader, &loads) == 0);
    for (i = 0; i < ROUNDS; i++) {
        r = kw_pm_suspend();
        suspended += r == KW_OK;
        busy += r == KW_EBUSY;          /* the loader is at work; no driver here refuses */
        failed += r != KW_OK && r != KW_EBUSY;
        sched_yield();
        while ((r = kw_pm_resume()) == KW_EBUSY)
            sched_yield();
        failed += r != 0;
        usleep(20);
    }
    set(&go, 0);
    for (i = 0; i < 3; i++)
        pthread_join(t[i], NULL);
    set(&irq_stop, 1);
    pthread_join(irq, NULL);
    printf("power: %d rounds, %d refused, %d loads, %d references, %d operations\n", suspended, busy, loads, used[0] + used[1],
           ops_done);
    CHECK(failed == 0 && wrong_result == 0 && no_power == 0 && stray_irqs == 0);
    CHECK(suspended > ROUNDS / 10 && loads > 10 && used[0] + used[1] > 100 && ops_done > 100);
    r = kw_driver_unregister(&pw_drv);
    CHECK(r == KW_OK || r == KW_ENODEV);
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_dyn0.state->refs == 0);
    CHECK(kw_dev_dyn0.state->flags == 0 && !get(&hw_on));
    CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(&kw_dev_rt0) && kw_irq_spurious == 0);
}

/* ---- 4: a provider and its consumer, two modules ------------------------------------------------------------- */
static int provider_gone;               /* the consumer has found its provider missing */
static int consumers;

/* The consumer may call its provider in probe() and in remove(). */
static void need_provider(const struct kw_device *dev)
{
    const struct kw_device *p = ((const struct rtbad_cfg *)dev->cfg)->provider;
    int i;

    for (i = 0; i < 3; i++) {
        if (kw_dev_state(p) != KW_DEV_READY || p->drv != &pw_drv || !get(&hw_on))
            count(&provider_gone);
        sched_yield();
    }
}
static int co_probe(const struct kw_device *dev) { need_provider(dev); return KW_OK; }
static void co_remove(const struct kw_device *dev) { need_provider(dev); consumers++; }
static int co_isr(const struct kw_device *dev) { (void)dev; return 0; }    /* its device has a line, so it needs one */
static const struct kw_driver co_drv = { .isr = co_isr, .probe = co_probe, .remove = co_remove };

struct load { const struct kw_driver *drv; uint32_t compat; int loads, refused, wrong; };
static void *load_and_unload(void *arg)
{
    struct load *l = arg;
    int i, r;

    for (i = 0; i < LOADS; i++) {
        r = kw_driver_register(l->drv, l->compat);
        l->loads += r == KW_OK;
        l->wrong += r != KW_OK && r != KW_EBUSY && r != KW_ENODEV && r != KW_EEXIST;
        sched_yield();
        r = kw_driver_unregister(l->drv);
        l->refused += r == KW_EBUSY;
        l->wrong += r != KW_OK && r != KW_EBUSY && r != KW_ENODEV;
        if ((i & 7) == 0)
            usleep(20);
    }
    return NULL;
}

static void test_provider(void)
{
    static struct load l[2] = { { &pw_drv, KW_DT_COMPAT_RTMOD, 0, 0, 0 }, { &co_drv, KW_DT_COMPAT_RTBAD, 0, 0, 0 } };
    pthread_t t[2];
    int i, r;

    for (i = 0; i < 2; i++)
        CHECK(pthread_create(&t[i], NULL, load_and_unload, &l[i]) == 0);
    for (i = 0; i < 2; i++)
        pthread_join(t[i], NULL);
    r = kw_driver_unregister(&co_drv);          /* the last unload of either may have been refused */
    CHECK(r == KW_OK || r == KW_ENODEV);
    r = kw_driver_unregister(&pw_drv);
    CHECK(r == KW_OK || r == KW_ENODEV);
    printf("provider: %d loads, %d refused unloads; consumer: %d loads, %d unloads\n", l[0].loads, l[0].refused, l[1].loads,
           consumers);
    CHECK(l[0].wrong == 0 && l[1].wrong == 0 && provider_gone == 0);
    CHECK(l[0].loads > 10 && l[0].refused > 0 && l[1].loads > 10 && consumers == l[1].loads);
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_state(&kw_dev_dyn1) == KW_DEV_UNBOUND);
}

int main(void)
{
    static struct regtest_model m[3];
    static const struct kw_sim_region r[3] = {
        { KW_DT_RT0_REG_BASE, KW_DT_RT0_REG_SIZE, &regtest_model_ops, &m[0], "rt0" },
        { KW_DT_RT1_REG_BASE, KW_DT_RT1_REG_SIZE, &regtest_model_ops, &m[1], "rt1" },
        { KW_DT_RT2_REG_BASE, KW_DT_RT2_REG_SIZE, &regtest_model_ops, &m[2], "rt2" },
    };
    static const uint32_t line[3] = { KW_DT_RT0_IRQ, KW_DT_RT1_IRQ, KW_DT_RT2_IRQ };
    int i;

    setvbuf(stdout, NULL, _IOLBF, 0);
    kw_sim_bus_reset();
    for (i = 0; i < 3; i++) {
        struct kw_sim_model_cfg cfg = { .irq = { line[i] } };

        regtest_model_init(&m[i], &kw_sim_host_env, &cfg);
        CHECK(kw_sim_bus_map(&r[i]) == KW_OK);
    }
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0);
    test_sequences();
    if (failures == 0) {                /* a core that is "busy" for ever would only repeat itself */
        test_module();
        test_error();
        test_power();
        test_provider();
    }
    CHECK(kw_sim_violations == 0);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
