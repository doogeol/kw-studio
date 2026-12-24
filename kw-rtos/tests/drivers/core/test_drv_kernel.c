/* Host test: the driver core and drivers on the REAL kernel, with 1 to 4 simulated cores. What the stand-in kernel of
 * test_drv_core.c cannot show: threads that block in a driver, handlers that run on the interrupt core at the same time,
 * cores that come up one after the other.
 *
 *   boot       the boot core uses an early device while the other cores are up and wait for it
 *   load       threads and one device; sequences of the core; a driver that comes and goes under its users; suspend and
 *              resume under load
 *   held       the handler stands still at an exact place while a thread on another core times out, ends, suspends the
 *              device or removes its driver: places that a free run meets once in a million operations
 *   queue      threads that wait for the lock of a device: priority inheritance, a driver that is replaced meanwhile, a
 *              thread that does not get to run although the lock is its own
 *
 * rt0 is served by the driver of regtest_drv.c, dyn0 and dyn2 by the loadable one below. Time of the hardware moves with
 * the ticks and stops when a test wants an operation to last. Nothing here measures host time: a pause of the whole
 * process changes no result. */
#include <unistd.h>
#include "kw_test_pool.h"
#include <kw/kw_arch.h>
#include "devicetree_generated.h"
#include <kw/dtcfg/rtmod.h>
#include "regtest.h"
#include "regtest_model.h"
#include "kw_sim.h"
#include "kw_sim_bus.h"

/* A negative control (CMakeLists.txt) plants one defect and runs the one test that must find it. */
#define SEQUENCES 1
#define STALE     2
#define WAKE      3
#define LOCK      4
#define HELD      5
#ifndef DRV_KERNEL_ONLY
#define DRV_KERNEL_ONLY 0               /* all */
#endif
static int skipped(int test) { return DRV_KERNEL_ONLY != 0 && DRV_KERNEL_ONLY != test; }

/* The waits of the drivers, with a place inside kw_drv_wake() where the handler can be held. */
static int notify_or_hold(kw_thread_t *t, uint32_t bits);
#define kw_thread_notify notify_or_hold
#if DRV_KERNEL_ONLY == WAKE
#include "kw_drv_wait_no_mark.c"
#else
#include "../../../drivers/core/kw_drv_wait.c"
#endif
#undef kw_thread_notify

#define ROUNDS   1000
#define LONG_US  2000000u               /* a time-out that does not end the operation in this test */
#define LAST     (cores - 1u)           /* a core that takes no device interrupt, if there is one */

static uint32_t cores;                  /* number of cores: NCORES, for the compiler a variable */

static int      get(const int *p)       { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void     set(int *p, int v)      { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static uint32_t count(uint32_t *p)      { return __atomic_add_fetch(p, 1u, __ATOMIC_SEQ_CST); }
static uint32_t value(const uint32_t *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }

/* Waits, tick by tick, until the condition holds. */
#define UNTIL(cond) do { \
        uint32_t left_ = 20000; \
        while (!(cond) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware */

/* ---- the hardware ------------------------------------------------------------------------------------- */
static struct regtest_model m0, m1, m2, m3, m5;
static uint64_t hw_stop;                /* the clock of the devices stands still until the bus has this time */
static struct kw_sim_env hw_env;

static uint64_t hw_now(void *host)
{
    uint64_t now = kw_sim_host_env.now_us(host);

    return now < __atomic_load_n(&hw_stop, __ATOMIC_SEQ_CST) ? 0u : now;
}

/* From now on no operation completes until the bus has the time `until`: ~0 for ever, 0 go on. */
static void hw_hold(uint64_t until) { __atomic_store_n(&hw_stop, until, __ATOMIC_SEQ_CST); }

/* ---- a handler that is held ----------------------------------------------------------------------------- */
static uintptr_t hold_addr;             /* the handler is held right after its next access to this register: 0 never */
static int hold_write;
static void (*hold_fn)(void);

static void hold_at(uintptr_t addr, int is_write, void (*fn)(void))
{
    hold_fn = fn;
    hold_write = is_write;
    __atomic_store_n(&hold_addr, addr, __ATOMIC_SEQ_CST);
}

/* The held handler goes on with time: a more urgent interrupt, the tick, arrives on its core. */
static void nested_tick(void)
{
    kw_sim_time_advance(TICK_US);
    kw_tick_advance(1);
    usleep(100);                        /* the other cores run */
}

static uint32_t acks, acks_irq_core;    /* interrupt causes of rt0 acknowledged by an interrupt; on the right core */
static uint32_t looks;                  /* ... and by the last look of a wait */
static uint32_t bad_access;             /* accesses to rt0 while it is suspended */
static int suspended;

static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t val, int is_write)
{
    (void)arg; (void)width;
    if (addr - KW_DT_RT0_REG_BASE < KW_DT_RT0_REG_SIZE && get(&suspended))
        (void)count(&bad_access);
    if (!kw_is_in_isr()) {
        if (addr == KW_DT_RT0_REG_BASE + RT_STATUS && is_write && val == RT_STATUS_DONE)
            (void)count(&looks);        /* the clean-up of a time-out writes both bits */
        return;
    }
    if (addr == KW_DT_RT0_REG_BASE + RT_STATUS && is_write) {
        if (kw_core_id() == KW_CFG_IRQ_CORE)
            (void)count(&acks_irq_core);
        (void)count(&acks);
    }
    if (is_write == hold_write && addr == __atomic_load_n(&hold_addr, __ATOMIC_SEQ_CST)) {
        hold_at(0, 0, hold_fn);
        hold_fn();
    }
}

/* ---- the loadable driver -------------------------------------------------------------------------------- */
struct rtmod_data {
    kw_drv_mutex_t lock;                /* first: locked_run() takes it, too */
    struct kw_drv_wait wait;
    kw_drv_spin_t irq_lock;
};
_Static_assert(sizeof(struct rtmod_data) <= KW_DT_DATA_WORDS_RTMOD * sizeof(uintptr_t), "rtmod: raise data-words in rtmod.json");
static int gone[2];                     /* the driver of dyn0, of dyn2 has been removed */
static uint32_t late_calls;             /* calls of the driver after that */
static uint32_t inside, overlaps;       /* threads in an operation of dyn2; how often there were two */

static int *gone_of(const struct kw_device *dev) { return &gone[dev == &kw_dev_dyn2]; }
static uintptr_t rtmod_base(const struct kw_device *dev) { return ((const struct rtmod_cfg *)dev->cfg)->res.base; }

static int rtmod_isr(const struct kw_device *dev)
{
    struct rtmod_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    uint32_t st = kw_reg_read32(rtmod_base(dev) + RT_STATUS) & (RT_STATUS_DONE | RT_STATUS_ERR);

    if (st != 0u) {
        kw_reg_write32(rtmod_base(dev) + RT_STATUS, st);
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);
    if (get(gone_of(dev)))
        (void)count(&late_calls);
    return st != 0u;
}

/* One operation of the hardware, with the lock held or, in probe(), alone. */
static int rtmod_go(const struct kw_device *dev, uint32_t timeout_us)
{
    struct rtmod_data *d = dev->data;
    uint32_t key;
    int r;

    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_set32(rtmod_base(dev) + RT_CTRL, RT_CTRL_START);
    r = kw_drv_wait(&d->wait, dev, rtmod_isr, timeout_us);
    if (r != KW_OK) {
        key = kw_drv_spin_lock(&d->irq_lock);
        kw_reg_clear32(rtmod_base(dev) + RT_CTRL, RT_CTRL_EN);
        kw_reg_write32(rtmod_base(dev) + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
        kw_reg_set32(rtmod_base(dev) + RT_CTRL, RT_CTRL_EN);
        kw_drv_spin_unlock(&d->irq_lock, key);
    }
    return r;
}

static int rtmod_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    struct rtmod_data *d = dev->data;
    int r;

    (void)ctrl;
    if (get(gone_of(dev)))
        (void)count(&late_calls);
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (dev == &kw_dev_dyn2 && count(&inside) != 1u)
        (void)count(&overlaps);
    r = kw_dev_is_ready(dev) ? rtmod_go(dev, timeout_us) : KW_ENODEV;
    if (dev == &kw_dev_dyn2)
        (void)__atomic_sub_fetch(&inside, 1u, __ATOMIC_SEQ_CST);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static void (*probe_hook)(void);        /* called once, by the next probe() */

static int rtmod_probe(const struct kw_device *dev)
{
    struct rtmod_data *d = dev->data;
    void (*hook)(void) = probe_hook;

    probe_hook = NULL;
    if (hook != NULL)
        hook();
    (void)kw_drv_class_part(dev, offsetof(struct rtmod_data, wait), &d->lock);
    set(gone_of(dev), 0);
    kw_reg_write32(rtmod_base(dev) + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
    kw_reg_write32(rtmod_base(dev) + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN | KW_FIELD_PREP(RT_CTRL_DELAY, 1u));
    return rtmod_go(dev, 1000);         /* its lines are off: this wait polls */
}

static void rtmod_remove(const struct kw_device *dev)
{
    struct rtmod_data *d = dev->data;

    if (kw_drv_mutex_lock(&d->lock) == KW_OK) {
        kw_reg_write32(rtmod_base(dev) + RT_CTRL, 0u);
        set(gone_of(dev), 1);
        kw_drv_mutex_unlock(&d->lock);
    }
}

static int rtmod_suspend(const struct kw_device *dev)
{
    struct rtmod_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);

    if (r == KW_OK) {
        kw_reg_clear32(rtmod_base(dev) + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN);
        kw_drv_mutex_unlock(&d->lock);
    }
    return r;
}

static int rtmod_resume(const struct kw_device *dev)
{
    kw_reg_write32(rtmod_base(dev) + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN | KW_FIELD_PREP(RT_CTRL_DELAY, 1u));
    return KW_OK;
}

static const struct kw_test_ops rtmod_ops = { .run = rtmod_run };
static const struct kw_driver rtmod_drv = {
    .isr = rtmod_isr, .probe = rtmod_probe, .remove = rtmod_remove, .suspend = rtmod_suspend, .resume = rtmod_resume,
    .api = &rtmod_ops,
};

/* The memory of the module. While the driver is not loaded something else stands there: calls that are counted. */
static struct { struct kw_driver drv; struct kw_test_ops api; } image;

static int  freed_op(const struct kw_device *dev) { (void)dev; (void)count(&late_calls); return KW_EIO; }
static void freed_remove(const struct kw_device *dev) { (void)freed_op(dev); }
static int  freed_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    (void)ctrl; (void)timeout_us;
    return freed_op(dev);
}

static int load(void)
{
    image.api = rtmod_ops;
    image.drv = rtmod_drv;
    image.drv.api = &image.api;
    return kw_test_driver_register(&image.drv, KW_DT_COMPAT_RTMOD);
}

/* What the module loader does first. by_range: with the block of the module, else with the driver object. */
static int unload(int by_range)
{
    int r = by_range ? kw_driver_unregister_range(&image, &image + 1) : kw_driver_unregister(&image.drv);

    if (r == KW_OK) {
        image.drv = (struct kw_driver){ freed_op, freed_op, freed_remove, freed_op, freed_op, &image.api };
        image.api.run = freed_run;
    }
    return r;
}

/* The same until no thread has the lock of a device in its hands: how long one takes to leave is up to the scheduler. */
static int unload_all_left(int by_range)
{
    uint32_t tries = 100;
    int r;

    while ((r = unload(by_range)) == KW_EBUSY && --tries != 0u)
        ;
    return r;
}

/* ---- boot ----------------------------------------------------------------------------------------------- */
/* The boot core before it schedules: nothing may block, whatever the other cores do. */
static void boot_context(void)
{
    uint64_t t0 = kw_sim_time_us();

    CHECK(kw_cores_online() == 0u && !kw_drv_can_block());
    kw_drv_sleep(250);
    CHECK(kw_sim_time_us() - t0 == 250u);                   /* it has spun */
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK);     /* polls, although the lines of the device are on */
    CHECK(kw_test_run(&kw_dev_rt0, 0, 100) == KW_ETIMEOUT);
    CHECK(kw_test_run(&kw_dev_rt0, 0, 10000) == KW_OK);
    CHECK(((struct regtest_data *)kw_dev_rt0.data)->wait.waiter == NULL);
    CHECK(kw_thread_state(kw_thread_self()) == KW_THREAD_RUNNING && kw_tick_get() == 0u);   /* the idle thread of core 0 */
}

static void model(struct regtest_model *m, struct kw_sim_region *r, uintptr_t base, uint32_t line, const char *name)
{
    struct kw_sim_model_cfg cfg = { .irq = { line } };

    regtest_model_init(m, &hw_env, &cfg);
    *r = (struct kw_sim_region){ base, KW_DT_RT0_REG_SIZE, &regtest_model_ops, m, name };
    CHECK(kw_sim_bus_map(r) == KW_OK);
}

void kw_test_boot(void)
{
    static struct kw_sim_region r[5];

    cores = NCORES;
    kw_sim_bus_reset();
    hw_env = kw_sim_host_env;
    hw_env.now_us = hw_now;
    model(&m0, &r[0], KW_DT_RT0_REG_BASE, KW_DT_RT0_IRQ, "rt0");
    model(&m1, &r[1], KW_DT_RT1_REG_BASE, KW_DT_RT1_IRQ, "rt1");
    model(&m2, &r[2], KW_DT_RT2_REG_BASE, KW_DT_RT2_IRQ, "rt2");
    model(&m3, &r[3], KW_DT_DYN0_REG_BASE, KW_DT_DYN0_IRQ, "dyn0");
    model(&m5, &r[4], KW_DT_DYN2_REG_BASE, KW_DT_DYN2_IRQ, "dyn2");
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(&kw_dev_rt0) && kw_dev_state(&kw_dev_rt1) == KW_DEV_UNBOUND);
    boot_context();
    CHECK(kw_arch_start_secondaries() == 0xFFFFFFFFu >> (32 - NCORES));
    usleep(20000);                      /* they arrive in kw_kernel_start() and wait for this core */
    boot_context();
    kw_sim_watch(watch, NULL);
}

/* ---- may the caller block? ------------------------------------------------------------------------------- */
static int answer[2];

static void ask(void *arg) { set(arg, kw_drv_can_block()); }
static void ask_held(void) { ask(&answer[1]); }

static void test_can_block(void)
{
    kw_timer_t tm;
    kw_tick_t t0;

    if (skipped(0))
        return;
    answer[0] = answer[1] = -1;
    CHECK(kw_drv_can_block() == 1);
    kw_timer_init(&tm, ask, &answer[0]);                    /* a timer callback is a handler */
    CHECK(kw_timer_start(&tm, 1, 0) == KW_OK);
    hold_at(KW_DT_RT0_REG_BASE + RT_STATUS, 0, ask_held);
    CHECK(kw_test_run(&kw_dev_rt0, 0, LONG_US) == KW_OK);   /* and so is the handler of a device */
    UNTIL(get(&answer[0]) != -1);
    CHECK(answer[0] == 0 && answer[1] == 0);
    kw_sched_lock();                                        /* keeps others off the core, not the caller from a wait */
    t0 = kw_tick_get();
    CHECK(kw_drv_can_block() == 1);
    kw_drv_sleep(2000);
    CHECK(kw_tick_get() - t0 >= 3u);
    CHECK(kw_test_run(&kw_dev_rt0, 0, LONG_US) == KW_OK);
    kw_sched_unlock();
}

/* ---- load ------------------------------------------------------------------------------------------------ */
static uint32_t n_ok, n_nodev, n_busy, n_other;

static void result(int r)
{
    (void)count(r == KW_OK ? &n_ok : r == KW_ENODEV ? &n_nodev : r == KW_EBUSY ? &n_busy : &n_other);
}

static void results_clear(void) { n_ok = n_nodev = n_busy = n_other = 0; }

static void unprobed_worker(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 20u * ROUNDS; i++)
        result(kw_test_run(&kw_dev_rt1, 0, 1000));
    (void)kw_sem_give(&done);
}

/* Threads that meet at a device whose probe() has not run, as when its provider has failed: its lock does not exist. */
static void test_never_probed(void)
{
    int i;

    if (skipped(0))
        return;
    results_clear();
    CHECK(kw_dev_state(&kw_dev_rt1) == KW_DEV_UNBOUND);
    for (i = 0; i < 4; i++)
        spawn("early", unprobed_worker, NULL, (uint8_t)(12 + i % 2), KW_AFFINITY_ANY);
    wait_done(4);
    CHECK(n_nodev == 80u * ROUNDS);
}

static void test_blocking_call(void)
{
    uint32_t before = acks, right = acks_irq_core;

    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_rt0) && kw_dev_is_ready(&kw_dev_rt1) && kw_dev_is_ready(&kw_dev_rt2));
    if (skipped(0))
        return;
    CHECK(kw_test_run(&kw_dev_rt0, 0, LONG_US) == KW_OK);
    CHECK(acks - before == 1u && acks_irq_core - right == 1u && looks == 0u);
}

static void op_worker(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < ROUNDS; i++) {
        int r = kw_test_run(&kw_dev_rt0, 0, LONG_US);

        result(r);
        if (r == KW_ENODEV)
            (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

static void test_two_threads(void)
{
    uint32_t starts = value(&m0.starts);

    if (skipped(0))
        return;
    results_clear();
    spawn("op", op_worker, NULL, 12, KW_AFFINITY_ANY);
    spawn("op", op_worker, NULL, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(n_ok == 2u * ROUNDS && value(&m0.starts) - starts == 2u * ROUNDS && looks == 0u);
}

static void ref_worker(void *arg)
{
    uint32_t i;

    for (i = 0; i < ROUNDS; i++) {
        int r = kw_dev_get(&kw_dev_rt0);

        result(r);
        if (arg != NULL && (r != KW_OK || i % 8u == 0u))
            (void)kw_thread_sleep(1);           /* sometimes with the reference in the hand */
        if (r == KW_OK)
            kw_dev_put(&kw_dev_rt0);
    }
    (void)kw_sem_give(&done);
}

static void test_references(void)
{
    int i;

    if (skipped(0))
        return;
    results_clear();
    for (i = 0; i < 4; i++)
        spawn("ref", ref_worker, NULL, 12, KW_AFFINITY_ANY);
    wait_done(4);
    CHECK(n_ok == 4u * ROUNDS && kw_dev_rt0.state->refs == 0);
}

static void sequence_worker(void *arg)
{
    uint32_t i;

    for (i = 0; i < 20u * ROUNDS; i++)
        result(arg != NULL ? kw_dev_init(1) : kw_pm_resume());
    (void)kw_sem_give(&done);
}

/* Two sequences of the core at once: one wins, the other is told so, and afterwards the core is free. */
static void test_sequences(void)
{
    if (skipped(SEQUENCES))
        return;
    results_clear();
    spawn("seq", sequence_worker, NULL, 12, KW_AFFINITY_ANY);
    spawn("seq", sequence_worker, &n_ok, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(n_ok + n_busy == 40u * ROUNDS && n_ok != 0u);
    CHECK(kw_pm_resume() == 0);
}

/* A user of a device that a module serves: a reference around its calls. */
static void user_worker(void *arg)
{
    uint32_t seed = 1u + *(const uint32_t *)arg, i;
    int r;

    for (i = 0; i < ROUNDS; i++) {
        /* The driver stays while anybody holds the device: without moments of rest it would never go. */
        seed = seed * 1103515245u + 12345u;
        (void)kw_thread_sleep((seed >> 16) % 12u);
        r = kw_dev_get(&kw_dev_dyn0);
        if (r == KW_OK) {
            r = kw_test_run(&kw_dev_dyn0, 0, LONG_US);
            if (r != KW_OK)
                r = KW_EIO;                     /* with a reference nothing but success is right */
            kw_dev_put(&kw_dev_dyn0);
        }
        result(r);
        if (r == KW_ENODEV)
            (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

static void test_module(void)
{
    static const uint32_t seed[3] = { 0, 77, 154 };
    kw_thread_t *t[3];
    uint32_t i, loads = 0, refused = 0;
    int r;

    if (skipped(0))
        return;
    results_clear();
    for (i = 0; i < 3u; i++)
        t[i] = spawn("user", user_worker, (void *)(uintptr_t)&seed[i], 12, KW_AFFINITY_ANY);
    while (kw_thread_state(t[0]) != KW_THREAD_DEAD || kw_thread_state(t[1]) != KW_THREAD_DEAD ||
           kw_thread_state(t[2]) != KW_THREAD_DEAD) {
        CHECK(load() == KW_OK);
        loads++;
        (void)kw_thread_sleep(loads % 4u);
        while ((r = unload((int)(loads & 1u))) == KW_EBUSY) {
            refused++;
            (void)kw_thread_sleep(1);
        }
        CHECK(r == KW_OK);
        if (loads % 3u == 0u)
            (void)kw_thread_sleep(2);           /* sometimes the others find the device without a driver */
    }
    wait_done(3);
    CHECK(n_ok + n_nodev + n_busy == 3u * ROUNDS && n_other == 0u && late_calls == 0u);
    CHECK(loads >= 100u && refused >= 100u && n_ok >= ROUNDS && n_nodev >= 1u);     /* else this run has tested nothing */
    CHECK(kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND && kw_dev_dyn0.state->refs == 0);
}

static void test_suspend(void)
{
    uint32_t i;

    if (skipped(0))
        return;
    results_clear();
    spawn("op", op_worker, NULL, 12, KW_AFFINITY_ANY);
    spawn("ref", ref_worker, &n_ok, 12, KW_AFFINITY_ANY);
    for (i = 0; i < 200u; i++) {
        CHECK(kw_pm_suspend() == KW_OK && kw_dev_state(&kw_dev_rt0) == KW_DEV_SUSPENDED);
        set(&suspended, 1);
        (void)kw_thread_sleep(1);
        set(&suspended, 0);
        CHECK(kw_pm_resume() == 0);
        (void)kw_thread_sleep(i % 5u);
    }
    wait_done(2);
    CHECK(n_ok + n_nodev == 2u * ROUNDS && bad_access == 0u && kw_dev_rt0.state->refs == 0);
}

/* ---- a time-out and the event at the same time -------------------------------------------------------------- */
static void set_delay(uint32_t units)
{
    kw_reg_update32(KW_DT_RT0_REG_BASE + RT_CTRL, RT_CTRL_DELAY, KW_FIELD_PREP(RT_CTRL_DELAY, units));
}

/* Operations of 2 to 3.7 ticks whose wait ends after 3: the tick that brings the interrupt also ends the wait. */
static void test_timeout_with_event(void)
{
    uint32_t i, ok = 0, late = 0, early = 0, missed = kw_drv_irq_missed, before = looks;

    if (skipped(0))
        return;
    for (i = 0; i < 400u; i++) {
        uint32_t delay = 20u + i % 18u;
        uint64_t t0;
        int r;

        if (i % 100u == 0u)
            CHECK(kw_thread_set_affinity(kw_thread_self(), i / 100u % 2u ? KW_AFFINITY_ANY : KW_CORE(LAST)) == KW_OK);
        set_delay(delay);
        t0 = kw_sim_time_us();
        r = kw_test_run(&kw_dev_rt0, 0, 1000);
        if (r == KW_OK && kw_sim_time_us() - t0 < delay * 100u)
            early++;                                        /* the completion of an operation before this one */
        ok += r == KW_OK;
        late += r == KW_ETIMEOUT;
    }
    set_delay(3);
    CHECK(ok + late == 400u && ok != 0u && late != 0u && early == 0u);
    /* "The interrupt did not arrive" is counted when the last look found the cause itself, and only then. */
    CHECK(kw_drv_irq_missed - missed == looks - before);
    kw_drv_irq_missed = missed;
    looks = before;
    CHECK(kw_test_run(&kw_dev_rt0, 0, LONG_US) == KW_OK && looks == before);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* The handler has cleared the cause of operation 1 and is held before its wake-up, until its thread has timed out and has
 * started operation 2, or time enough for that has passed. */
static int stale_1, stale_2;
static uint32_t stale_busy;

static void held_after_ack(void)
{
    uint32_t starts = value(&m0.starts), i;

    hw_hold(kw_sim_time_us() + 600000u);                    /* operation 2 lasts longer than this */
    for (i = 0; i < 300u && value(&m0.starts) == starts; i++)
        nested_tick();
}

static void stale_worker(void *arg)
{
    (void)arg;
    stale_1 = kw_test_run(&kw_dev_rt0, 0, 100);
    stale_2 = kw_test_run(&kw_dev_rt0, 0, LONG_US);
    stale_busy = regtest_model_reg(&m0, RT_BUSY8);          /* does the hardware still work on operation 2? */
    (void)kw_sem_give(&done);
}

static void test_stale_completion(void)
{
    uint32_t missed = kw_drv_irq_missed;

    if (skipped(STALE) || cores < 2u)                       /* on one core nothing runs beside a handler */
        return;
    hold_at(KW_DT_RT0_REG_BASE + RT_STATUS, 1, held_after_ack);
    spawn("stale", stale_worker, NULL, 12, KW_CORE(1));
    wait_done(1);
    CHECK(hold_addr == 0u);
    CHECK(stale_1 == KW_OK);                                /* its last look waited for the handler */
    CHECK(stale_2 == KW_OK && stale_busy == 0u);
    CHECK(kw_drv_irq_missed == missed);                     /* the interrupt has arrived, only late */
}

/* ---- the end of the thread that was woken --------------------------------------------------------------------- */
/* The handler is held inside kw_drv_wake(), after it has marked the wait as done and before it notifies the thread. The
 * wait times out, sees the mark, and the thread ends; its control block then belongs to somebody else. */
static struct { kw_thread_t t; uint32_t stack[STACK_WORDS]; } mortal;
static int wake_armed, wake_over, mortal_freed, mortal_result;
static uint32_t freed_in_wake;

static int notify_or_hold(kw_thread_t *t, uint32_t bits)
{
    uint32_t i;
    int r;

    if (t != &mortal.t || !get(&wake_armed) || !kw_is_in_isr())
        return kw_thread_notify(t, bits);
    set(&wake_armed, 0);
    for (i = 0; i < 300u && !get(&mortal_freed); i++)
        nested_tick();
    freed_in_wake = (uint32_t)get(&mortal_freed);
    r = kw_thread_notify(t, bits);
    set(&wake_over, 1);
    return r;
}

static void short_life(void *arg)
{
    (void)arg;
    mortal_result = kw_test_run(&kw_dev_rt0, 0, 100);
}

static void test_thread_ends(void)
{
    const uint8_t *p = (const uint8_t *)&mortal;
    uint32_t i, touched = 0;

    if (skipped(WAKE) || cores < 2u)
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(1)) == KW_OK);       /* not where the handler stands */
    set(&wake_armed, 1);
    CHECK(kw_thread_create(&mortal.t, "short", short_life, NULL, mortal.stack, sizeof mortal.stack, 12, KW_CORE(1)) == KW_OK);
    CHECK(kw_thread_join(&mortal.t, KW_FOREVER) == KW_OK);
    memset(&mortal, 0xA5, sizeof mortal);
    set(&mortal_freed, 1);
    while (!get(&wake_over))
        kw_thread_yield();
    (void)kw_thread_sleep(2);
    for (i = 0; i < sizeof mortal; i++)
        touched += p[i] != 0xA5u;
    CHECK(mortal_result == KW_OK && freed_in_wake == 0u && touched == 0u);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* ---- the end of a device while its handler runs --------------------------------------------------------------------- */
static int standing;                    /* the handler: 1 it stands, 2 it goes on */
static int left;                        /* the call that must wait for it has returned */

static void held_at_read(void)
{
    uint32_t i;

    set(&standing, 1);
    for (i = 0; i < 200u && !get(&left); i++)
        usleep(100);
    set(&standing, 2);
}

/* Starts an operation that no driver waits for; its interrupt is held right after it has read the cause. */
static void stand(uintptr_t base)
{
    set(&standing, 0);
    set(&left, 0);
    hold_at(base + RT_STATUS, 0, held_at_read);
    kw_reg_set32(base + RT_CTRL, RT_CTRL_START);
    while (get(&standing) == 0)
        kw_thread_yield();
}

static void test_handler_against_end(void)
{
    int r, was;

    if (skipped(0) || cores < 2u)
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(1)) == KW_OK);
    stand(KW_DT_RT0_REG_BASE);
    r = kw_pm_suspend();
    was = get(&standing);
    set(&suspended, 1);
    set(&left, 1);
    CHECK(r == KW_OK && was == 2);                          /* it came back when the handler had gone on, not before */
    (void)kw_thread_sleep(2);
    set(&suspended, 0);
    CHECK(bad_access == 0u && kw_pm_resume() == 0 && kw_test_run(&kw_dev_rt0, 0, LONG_US) == KW_OK);

    CHECK(load() == KW_OK);
    stand(KW_DT_DYN0_REG_BASE);
    r = unload(1);
    was = get(&standing);
    set(&left, 1);
    CHECK(r == KW_OK && was == 2);
    (void)kw_thread_sleep(2);
    CHECK(late_calls == 0u && kw_dev_state(&kw_dev_dyn0) == KW_DEV_UNBOUND);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* ---- threads that block in a driver -------------------------------------------------------------------------------- */
static int blocked_result;

static void blocked_user(void *arg)
{
    (void)arg;
    if ((blocked_result = kw_dev_get(&kw_dev_dyn0)) == KW_OK) {
        blocked_result = kw_test_run(&kw_dev_dyn0, 0, LONG_US);
        (void)kw_sem_give(&done);
        kw_dev_put(&kw_dev_dyn0);
    }
    (void)kw_sem_give(&done);
}

/* A thread waits inside the driver: every way to take the driver away is refused at once and changes nothing. */
static void test_blocked_in_driver(void)
{
    kw_thread_t *t;
    uint32_t starts;

    if (skipped(0))
        return;
    CHECK(load() == KW_OK);
    starts = value(&m3.starts);
    hw_hold(~(uint64_t)0);
    t = spawn("user", blocked_user, NULL, 12, KW_AFFINITY_ANY);
    UNTIL(value(&m3.starts) != starts && kw_thread_state(t) == KW_THREAD_BLOCKED);
    CHECK(unload(1) == KW_EBUSY && unload(0) == KW_EBUSY);
    CHECK(kw_dev_is_ready(&kw_dev_dyn0) && kw_dev_is_ready(&kw_dev_dyn2) && kw_dev_dyn0.state->refs == 1);
    CHECK((kw_dev_dyn0.state->flags & KW_DEV_F_IRQ) && kw_thread_state(t) == KW_THREAD_BLOCKED);
    hw_hold(0);
    wait_done(2);
    CHECK(blocked_result == KW_OK && kw_thread_join(t, 1000) == KW_OK && unload(1) == KW_OK && late_calls == 0u);
}

/* What the core of a class with a lock does (serial, i2c, spi, spmi, mmc, dma): its users hold no reference, and the lock
 * lies in the data of the device, which outlives every driver. */
static int locked_run(const struct kw_device *dev)
{
    kw_drv_mutex_t *lock = dev->data;
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(lock)) < 0)
        return r;
    r = kw_dev_is_ready(dev) ? kw_test_run(dev, 0, LONG_US) : KW_ENODEV;
    kw_drv_mutex_unlock(lock);
    return r;
}

static void locked_once(void *arg)
{
    (void)arg;
    result(locked_run(&kw_dev_dyn2));
    (void)kw_sem_give(&done);
}

static void locked_worker(void *arg)
{
    uint32_t seed = 1u + *(const uint32_t *)arg, i;

    for (i = 0; i < ROUNDS / 2u; i++) {
        seed = seed * 1103515245u + 12345u;
        if ((seed >> 16) % 4u != 0u)
            (void)kw_thread_sleep((seed >> 16) % 4u);
        result(locked_run(&kw_dev_dyn2));
    }
    (void)kw_sem_give(&done);
}

/* A driver is removed while one thread works in it and others wait for the lock, and the next driver is there at once: the
 * unregister returns when the last of them has seen that the device is not ready, and has left. */
static void test_replaced_under_waiters(void)
{
    static const uint32_t seed[3] = { 3, 50, 1234 };
    const kw_mutex_t *lock = kw_dev_dyn2.data;
    uint32_t round, i;
    kw_thread_t *t[3];

    if (skipped(0))
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(LAST)) == KW_OK);
    results_clear();
    for (round = 0; round < 5u; round++) {
        uint32_t starts;
        kw_tick_t t0;

        CHECK(load() == KW_OK);
        starts = value(&m5.starts);
        hw_hold(~(uint64_t)0);
        for (i = 0; i < 3u; i++) {
            t[i] = spawn("late", locked_once, NULL, (uint8_t)(12u + i), KW_CORE(LAST));
            UNTIL(value(&m5.starts) != starts && kw_thread_state(t[i]) == KW_THREAD_BLOCKED);
        }
        hw_hold(kw_sim_time_us() + 50000u);
        t0 = kw_tick_get();
        CHECK(unload_all_left(1) == KW_OK && inside == 0u);
        CHECK(kw_tick_get() - t0 < LONG_US / 2000u);        /* the operation ended with its event: no time-out was needed */
        CHECK(lock->owner == NULL && lock->nwait == 0u);    /* nobody is left on its way in or out */
        CHECK(load() == KW_OK);
        CHECK(locked_run(&kw_dev_dyn2) == KW_OK);
        wait_done(3);
        CHECK(lock->owner == NULL && lock->nwait == 0u);
        CHECK(unload_all_left(0) == KW_OK);
    }
    CHECK(n_ok + n_nodev == 15u && n_ok >= 5u);
    CHECK(overlaps == 0u && late_calls == 0u);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);

    /* the same without a plan, on every core */
    results_clear();
    for (i = 0; i < 3u; i++)
        t[i] = spawn("locked", locked_worker, (void *)(uintptr_t)&seed[i], (uint8_t)(11u + i), KW_AFFINITY_ANY);
    for (round = 0; kw_thread_state(t[0]) != KW_THREAD_DEAD || kw_thread_state(t[1]) != KW_THREAD_DEAD ||
                    kw_thread_state(t[2]) != KW_THREAD_DEAD; round++) {
        CHECK(load() == KW_OK);
        (void)kw_thread_sleep(round % 5u);
        CHECK(unload_all_left((int)(round & 1u)) == KW_OK);
    }
    wait_done(3);
    CHECK(n_ok + n_nodev == 3u * (ROUNDS / 2u) && n_ok != 0u && n_nodev != 0u);
    CHECK(overlaps == 0u && late_calls == 0u && lock->owner == NULL && lock->nwait == 0u);
}

/* ---- priorities ------------------------------------------------------------------------------------------------------ */
static int urgent_done, spinning;
static uint32_t spin_limit_hit;
static uint8_t low_after;

static void low_user(void *arg)
{
    kw_thread_info_t info;

    (void)arg;
    result(kw_test_run(&kw_dev_rt0, 0, LONG_US));
    CHECK(kw_thread_get_info(kw_thread_self(), &info) == KW_OK);
    low_after = info.prio;
    (void)kw_sem_give(&done);
}

static void urgent_user(void *arg)
{
    (void)arg;
    result(kw_test_run(&kw_dev_rt0, 0, LONG_US));
    set(&urgent_done, 1);
    (void)kw_sem_give(&done);
}

static void spinner(void *arg)
{
    kw_tick_t t0 = kw_tick_get();

    (void)arg;
    set(&spinning, 1);
    while (!get(&urgent_done) && kw_tick_get() - t0 < 2000u) { }
    spin_limit_hit = !get(&urgent_done);
    (void)kw_sem_give(&done);
}

/* An urgent thread waits for the device while a slow one works with it and a third, in between, never gives the core
 * away: the slow one has to finish its operation with the priority of the urgent one, also when its interrupt wakes it. */
static void test_priority(void)
{
    uint32_t starts = value(&m0.starts);
    kw_thread_t *low, *urgent;
    kw_thread_info_t info;

    if (skipped(0))
        return;
    results_clear();
    hw_hold(~(uint64_t)0);
    low = spawn("low", low_user, NULL, 20, KW_CORE(LAST));
    UNTIL(value(&m0.starts) != starts && kw_thread_state(low) == KW_THREAD_BLOCKED);
    urgent = spawn("urgent", urgent_user, NULL, 8, KW_CORE(LAST));
    UNTIL(kw_thread_state(urgent) == KW_THREAD_BLOCKED);
    CHECK(kw_thread_get_info(low, &info) == KW_OK && info.prio == 8);
    spawn("spinner", spinner, NULL, 15, KW_CORE(LAST));
    UNTIL(get(&spinning));
    hw_hold(0);
    wait_done(3);
    CHECK(n_ok == 2u && spin_limit_hit == 0u && low_after == 20);
}

/* ---- a thread that is held back with the lock of a device ---------------------------------------------------------------- */
static int held;                        /* 1: the holder has the lock; 2: it gives it back */

static void lock_holder(void *arg)
{
    kw_drv_mutex_t *lock = kw_dev_dyn2.data;

    (void)arg;
    CHECK(kw_dev_is_ready(&kw_dev_dyn2) && kw_drv_mutex_lock(lock) == KW_OK);
    set(&held, 1);
    while (get(&held) != 2)
        (void)kw_thread_sleep(1);
    CHECK(kw_mutex_unlock(lock) == KW_OK);
    (void)kw_sem_give(&done);
}

/* A thread waits for the lock of the class and gets it, and a more urgent one keeps the core busy, so that it does not run.
 * The unregister gives up after its time and the module stays loaded; a later one finds that the thread has left. */
static void test_waiter_held_back(void)
{
    const kw_mutex_t *lock = kw_dev_dyn2.data;
    kw_thread_t *late;
    kw_tick_t t0;

    if (skipped(HELD))
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(LAST)) == KW_OK);
    results_clear();
    set(&held, 0);
    set(&spinning, 0);
    set(&urgent_done, 0);
    CHECK(load() == KW_OK);
    spawn("holder", lock_holder, NULL, 12, KW_CORE(LAST));
    UNTIL(get(&held) == 1);
    late = spawn("late", locked_once, NULL, 14, KW_CORE(LAST));
    UNTIL(kw_thread_state(late) == KW_THREAD_BLOCKED && lock->nwait != 0u);
    spawn("spinner", spinner, NULL, 13, KW_CORE(LAST));
    UNTIL(get(&spinning));
    set(&held, 2);                                          /* remove() waits for the holder, then the late one has the lock */
    t0 = kw_tick_get();
    CHECK(unload(1) == KW_EBUSY && lock->owner == late && n_nodev == 0u);
    CHECK(kw_tick_get() - t0 >= KW_MS(KW_CFG_MOD_KILL_WAIT_MS));
    CHECK(kw_dev_dyn2.drv == &image.drv && kw_dev_dyn0.drv == &image.drv);
    CHECK(kw_dev_state(&kw_dev_dyn2) == KW_DEV_FAILED && kw_dev_error(&kw_dev_dyn2) == KW_EBUSY && locked_run(&kw_dev_dyn2) == KW_ENODEV);
    set(&urgent_done, 1);
    wait_done(3);
    CHECK(n_nodev == 1u && n_ok == 0u && spin_limit_hit == 0u && lock->owner == NULL && lock->nwait == 0u);
    CHECK(unload(1) == KW_OK && kw_dev_state(&kw_dev_dyn2) == KW_DEV_UNBOUND && late_calls == 0u);
    CHECK(load() == KW_OK && locked_run(&kw_dev_dyn2) == KW_OK && unload_all_left(1) == KW_OK);        /* and all is well again */
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* Another thread has found the device ready and is held back before it takes the lock. Meanwhile the driver is replaced;
 * the thread takes the lock in the middle of that, and it stays its own: no probe() creates it a second time. */
static kw_thread_t *early_bird;
static int bird, bird_result;           /* 1: it has asked for the state; 2: it takes the lock; 3: it has it; 4: it gives it back */

static void early_bird_fn(void *arg)
{
    kw_drv_mutex_t *lock = kw_dev_dyn2.data;

    (void)arg;
    CHECK(kw_dev_is_ready(&kw_dev_dyn2));
    set(&bird, 1);
    while (get(&bird) != 2)
        (void)kw_thread_sleep(1);
    CHECK(kw_drv_mutex_lock(lock) == KW_OK);
    set(&bird, 3);
    while (get(&bird) != 4)
        (void)kw_thread_sleep(1);
    bird_result = kw_mutex_unlock(lock);                    /* KW_EPERM: somebody has created it anew */
    (void)kw_sem_give(&done);
}

static void let_it_in(void)
{
    set(&bird, 2);
    UNTIL(get(&bird) == 3);
}

static void test_lock_is_created_once(void)
{
    const kw_mutex_t *lock = kw_dev_dyn2.data;
    uint32_t i;

    if (skipped(LOCK))
        return;
    results_clear();
    set(&bird, 0);
    CHECK(load() == KW_OK);
    early_bird = spawn("early", early_bird_fn, NULL, 12, KW_AFFINITY_ANY);
    UNTIL(get(&bird) == 1);
    CHECK(unload_all_left(1) == KW_OK);
    probe_hook = let_it_in;                                 /* in the probe of dyn0; the data of dyn2 is cleared after it */
    CHECK(load() == KW_OK && lock->owner == early_bird);
    spawn("late", locked_once, NULL, 12, KW_AFFINITY_ANY);
    for (i = 0; i < 100u && lock->nwait == 0u; i++)         /* it waits for the lock; the other one gives it back then */
        (void)kw_thread_sleep(1);
    set(&bird, 4);
    wait_done(2);
    CHECK(bird_result == KW_OK && n_ok == 1u && lock->owner == NULL && lock->nwait == 0u);
    CHECK(unload_all_left(1) == KW_OK && overlaps == 0u);
}

/* ---- the end ----------------------------------------------------------------------------------------------------------- */
static void test_nothing_left(void)
{
    if (kw_sim_violations != 0u || kw_drv_irq_missed != 0u || kw_irq_spurious != 0u)
        printf("missed %u, spurious %u, line %u; violation: %s\n", (unsigned)kw_drv_irq_missed, (unsigned)kw_irq_spurious,
               kw_irq_spurious_line, kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    CHECK(kw_drv_irq_missed == 0u && kw_irq_spurious == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_never_probed)
    KW_TEST(test_blocking_call)
    KW_TEST(test_can_block)
    KW_TEST(test_two_threads)
    KW_TEST(test_references)
    KW_TEST(test_sequences)
    KW_TEST(test_module)
    KW_TEST(test_suspend)
    KW_TEST(test_timeout_with_event)
    KW_TEST(test_stale_completion)
    KW_TEST(test_thread_ends)
    KW_TEST(test_handler_against_end)
    KW_TEST(test_blocked_in_driver)
    KW_TEST(test_replaced_under_waiters)
    KW_TEST(test_priority)
    KW_TEST(test_waiter_held_back)
    KW_TEST(test_lock_is_created_once)
    KW_TEST(test_nothing_left)
KW_TESTS_END
