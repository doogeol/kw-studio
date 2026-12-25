/* Host test of class timer and driver xtimer on the stand-in of the kernel: one host thread and the virtual time of the bus,
 * so that the counter passes a value at an exact place. One count is one microsecond. Also what a module may do with an
 * alarm, and what a device answers that waits for a loadable driver. */
#include <stdio.h>
#include <string.h>
#include "clk_reg_model.h"
#include "clock/clk_reg.h"
#include "core/kw_core.h"
#include "devicetree_generated.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "timer/xtimer.h"
#include "xtimer_model.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/timmod.h>
#include <kw/dtcfg/xtimer.h>

#define TM      (&kw_dev_tm0)
#define DATA    ((struct xtimer_data *)TM->data)
/* The clock of the timer: its number, and the gate as its row in the devicetree says. */
#define CLOCK   (((const struct xtimer_cfg *)kw_dev_tm0.cfg)->res.clk.id)
#define ROW     (((const struct clk_reg_cfg *)kw_dev_clkc.cfg)->clocks[CLOCK])
#define GATE    ROW.gate_reg, ROW.gate_bit
#define CLOCK_DATA ((struct clk_reg_data *)kw_dev_clkc.data)
#define COUNT_OF_CLOCK (CLOCK_DATA->count[CLOCK])

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct clk_reg_model clk;
static struct xtimer_model hw;
static const struct kw_sim_region r_clk = { KW_DT_CLKC_REG_BASE, KW_DT_CLKC_REG_SIZE, &clk_reg_model_ops, &clk, "clkc" };
static const struct kw_sim_region r_tm = { KW_DT_TM0_REG_BASE, KW_DT_TM0_REG_SIZE, &xtimer_model_ops, &hw, "tm0" };

/* What the callbacks have seen. */
static struct seen {
    uint32_t calls, at[64], not_isr;
} old, new;

static void note(void *arg)
{
    struct seen *s = arg;

    if (s->calls < 64u)
        s->at[s->calls] = xtimer_model_count(&hw);
    s->calls++;
    s->not_isr += !kw_is_in_isr();
}

/* Power-on state of the chip, with this value in the counter; the devices are probed, the caller is a thread. */
static int world(uint32_t start)
{
    struct kw_sim_model_cfg cfg = { .irq = { KW_DT_TM0_IRQ }, .param = { start, 2000000u, GATE }, .link = { &clk } };
    uint32_t i;

    kw_sim_bus_reset();
    kw_stub_reset();
    clk_reg_model_init(&clk, &kw_sim_host_env, NULL);
    xtimer_model_init(&hw, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&r_clk) == KW_OK && kw_sim_bus_map(&r_tm) == KW_OK);
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof(struct kw_devstate));
    memset(kw_dev_clkc.data, 0, sizeof(struct clk_reg_data));
    memset(TM->data, 0, sizeof(struct xtimer_data));
    memset(&old, 0, sizeof old);
    memset(&new, 0, sizeof new);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    return kw_dev_init(1);
}

/* The time moves by one count with every register access: the counter is as fast as the bus. */
static uint32_t compare;                        /* the last value that the driver has written to CMP */
static void step(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width;
    if (is_write && addr == KW_DT_TM0_REG_BASE + XTIMER_CMP)
        compare = value;
    kw_sim_time_advance(1);
}
static void fast(int on) { kw_sim_watch(on ? step : NULL, NULL); }

/* `n` counts pass, one at a time. */
static void pass(uint32_t n)
{
    while (n-- != 0u)
        kw_sim_time_advance(1);
}

static uint32_t reg(uint32_t off) { return kw_regfile_get(&hw.f, off); }

static void test_probe(void)
{
    CHECK(world(100) == 0 && kw_dev_is_ready(TM) && clk_reg_model_bit(&clk, GATE) && COUNT_OF_CLOCK == 1u);
    CHECK(reg(XTIMER_CTRL) == XTIMER_CTRL_EN && reg(XTIMER_PRESCALE) == 1u);
    CHECK(kw_hwtimer_get_freq(TM) == 1000000u && kw_hwtimer_read(TM) == 100u);
    pass(250);
    CHECK(kw_hwtimer_read(TM) == 350u && hw.matches == 0u && kw_stub_isr_count() == 0u);
    CHECK(kw_hwtimer_set_alarm(TM, 0, NULL, NULL) == KW_EINVAL && kw_hwtimer_set_periodic(TM, 5, NULL, NULL) == KW_EINVAL);
    CHECK(kw_hwtimer_set_periodic(TM, 1, note, &new) == KW_EINVAL && kw_hwtimer_set_periodic(TM, 0x80000000u, note, &new) == KW_EINVAL);
    CHECK(kw_hwtimer_cancel_alarm(TM) == KW_OK && reg(XTIMER_CTRL) == XTIMER_CTRL_EN);
}

static void test_alarm(void)
{
    CHECK(world(0) == 0);
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 1000u, note, &new) == KW_OK);
    pass(999);
    CHECK(new.calls == 0u);
    pass(1);
    CHECK(new.calls == 1u && new.at[0] == 1000u && new.not_isr == 0u && hw.forced == 0u);
    pass(3000);
    CHECK(new.calls == 1u && reg(XTIMER_CTRL) == XTIMER_CTRL_EN);
}

static void test_passed(void)
{
    uint32_t key;

    CHECK(world(100) == 0);
    key = kw_irq_lock();
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) - 5u, note, &new) == KW_OK);
    CHECK(new.calls == 0u && hw.forced == 1u);                  /* through the interrupt, not from inside the call */
    kw_irq_unlock(key);
    CHECK(new.calls == 1u && new.at[0] == 100u && new.not_isr == 0u);
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM), note, &new) == KW_OK && new.calls == 2u && new.at[1] == 100u);
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) - 0x7FFFFFFFu, note, &new) == KW_OK && new.calls == 3u);
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 0x7FFFFFFFu, note, &new) == KW_OK && new.calls == 3u);
    kw_sim_time_advance(0x7FFFFFFEu);
    CHECK(new.calls == 3u);
    pass(1);
    CHECK(new.calls == 4u);
}

/* An alarm n counts ahead while the counter moves with every access: whether it is passed on the way or not, one callback. */
static void test_near(void)
{
    uint32_t n, count;

    for (n = 0; n < 24u; n++) {
        CHECK(world(0xFFFFFFF0u) == 0);
        count = xtimer_model_count(&hw) + n;
        fast(1);
        CHECK(kw_hwtimer_set_alarm(TM, count, note, &new) == KW_OK);
        fast(0);
        pass(100);
        CHECK(new.calls == 1u && new.at[0] - count < 16u);
        kw_sim_time_advance(0xFFFFFFFFu);
        CHECK(new.calls == 1u && kw_sim_violations == 0u);
    }
}

/* An alarm is replaced while the counter passes the old one at every place of the call. */
static void test_replaced_on_the_way(void)
{
    uint32_t k;

    for (k = 1; k < 16u; k++) {
        CHECK(world(0) == 0);
        CHECK(kw_hwtimer_set_alarm(TM, 5000, note, &old) == KW_OK);
        xtimer_model_set_count(&hw, 5000u - k);
        fast(1);
        CHECK(kw_hwtimer_set_alarm(TM, 6000, note, &new) == KW_OK);
        fast(0);
        pass(2000);
        CHECK(new.calls == 1u && new.at[0] == 6000u && old.calls == 0u && kw_sim_violations == 0u);
    }
}

static void test_wrap(void)
{
    CHECK(world(0xFFFFFF00u) == 0);
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 0x200u, note, &new) == KW_OK);
    pass(0x1FF);
    CHECK(new.calls == 0u);
    pass(1);
    CHECK(new.calls == 1u && new.at[0] == 0x100u);
}

static uint32_t chain, chain_result, cancel_result;

static void again(void *arg)                    /* periodic by hand */
{
    note(arg);
    if (--chain != 0u)
        chain_result |= (uint32_t)kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 50u, again, arg);
}
static void cancels(void *arg)
{
    note(arg);
    cancel_result = (uint32_t)kw_hwtimer_cancel_alarm(TM);
}

static void test_replace_and_cancel(void)
{
    CHECK(world(0) == 0);
    CHECK(kw_hwtimer_set_alarm(TM, 100, note, &old) == KW_OK && kw_hwtimer_set_alarm(TM, 200, note, &new) == KW_OK);
    pass(300);
    CHECK(old.calls == 0u && new.calls == 1u && new.at[0] == 200u);
    CHECK(kw_hwtimer_set_alarm(TM, 400, note, &old) == KW_OK && kw_hwtimer_cancel_alarm(TM) == KW_OK);
    CHECK(kw_hwtimer_cancel_alarm(TM) == KW_OK);                /* nothing is pending */
    kw_sim_time_advance(0xFFFFFFFFu);
    kw_sim_time_advance(1);
    CHECK(old.calls == 0u);
    chain = 5;
    chain_result = 0;
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 50u, again, &old) == KW_OK);
    pass(1000);
    CHECK(old.calls == 5u && chain_result == 0u && old.at[4] - old.at[0] == 200u);
    cancel_result = 1;
    CHECK(kw_hwtimer_set_periodic(TM, 10, cancels, &old) == KW_OK);
    pass(100);
    CHECK(old.calls == 6u && cancel_result == (uint32_t)KW_OK && reg(XTIMER_CTRL) == XTIMER_CTRL_EN);
    CHECK(DATA->in_cb == 0u && DATA->cancelling == 0u);
}

static void test_periodic(void)
{
    uint32_t i, off = 0, key;

    CHECK(world(0xFFFFF000u) == 0);
    CHECK(kw_hwtimer_set_periodic(TM, 100, note, &new) == KW_OK);
    pass(99);
    CHECK(new.calls == 0u);
    pass(4901);
    CHECK(new.calls == 50u && hw.forced == 0u);
    for (i = 0; i < 50u; i++)
        off += new.at[i] != 0xFFFFF000u + 100u * (i + 1u);
    CHECK(off == 0u);
    key = kw_irq_lock();                        /* the handler comes three periods late */
    pass(350);
    CHECK(new.calls == 50u);
    kw_irq_unlock(key);
    CHECK(new.calls == 53u && hw.forced == 2u);
    pass(49);
    CHECK(new.calls == 53u);
    pass(1);
    CHECK(new.calls == 54u);                    /* on the grid again */
    kw_sim_time_advance(1000);                  /* one step of time over ten periods */
    CHECK(new.calls == 64u);
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 100u, note, &old) == KW_OK);      /* ends the periodic mode */
    pass(1000);
    CHECK(new.calls == 64u && old.calls == 1u && kw_sim_violations == 0u);
}

/* Periods as short as the call that sets them, on a counter as fast as the bus. */
static void test_short_period(void)
{
    uint32_t period, before, key;

    for (period = 2; period < 20u; period++) {
        CHECK(world(0xFFFFFFF8u) == 0);
        CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 3u, note, &old) == KW_OK);     /* a match in the middle of the call */
        key = kw_irq_lock();                    /* a handler that is slower than the period would never end */
        fast(1);
        CHECK(kw_hwtimer_set_periodic(TM, period, note, &new) == KW_OK);
        fast(0);
        kw_irq_unlock(key);
        CHECK(period > 2u || hw.forced != 0u);
        pass(period);
        CHECK(new.calls == (xtimer_model_count(&hw) - compare) / period + 1u && old.calls == 0u);     /* none is lost */
        before = new.calls;
        pass(100u * period);
        CHECK(new.calls - before == 100u && kw_sim_violations == 0u);
    }
}

static int suspend_result;
static void suspends(void *arg)
{
    note(arg);
    suspend_result = kw_drv_xtimer.suspend(TM);     /* as from a thread on another core: the callback is running */
}

static void test_suspend(void)
{
    uint32_t i;

    CHECK(world(0) == 0);
    CHECK(kw_hwtimer_set_alarm(TM, 100, note, &new) == KW_OK && kw_pm_suspend() == KW_EBUSY && kw_dev_is_ready(TM));
    pass(100);
    CHECK(new.calls == 1u && kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);      /* nothing is left of an alarm that has fired */
    CHECK(kw_hwtimer_set_periodic(TM, 100, note, &new) == KW_OK && kw_pm_suspend() == KW_EBUSY);
    pass(100);
    CHECK(new.calls == 2u && kw_hwtimer_cancel_alarm(TM) == KW_OK);
    for (i = 0; i < 3u; i++) {
        CHECK(kw_pm_suspend() == KW_OK && COUNT_OF_CLOCK == 0u && !clk_reg_model_bit(&clk, GATE));
        CHECK(kw_hwtimer_get_freq(TM) == 0u && kw_hwtimer_set_alarm(TM, 0, note, &new) == KW_ENODEV);
        CHECK(kw_hwtimer_set_periodic(TM, 5, note, &new) == KW_ENODEV && kw_hwtimer_cancel_alarm(TM) == KW_ENODEV);
        {   /* a handler that was entered before the suspend, and that gets its lock only now: no register, and no "nobody" */
            uint64_t n = kw_sim_access_count();

            CHECK(TM->drv->isr(TM) == 1 && kw_sim_access_count() == n);
        }
        pass(500);
        CHECK(kw_pm_resume() == 0 && COUNT_OF_CLOCK == 1u && reg(XTIMER_CTRL) == XTIMER_CTRL_EN);
    }
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 10u, note, &new) == KW_OK);
    pass(10);
    CHECK(new.calls == 3u);
    suspend_result = KW_OK;
    CHECK(kw_hwtimer_set_alarm(TM, kw_hwtimer_read(TM) + 10u, suspends, &new) == KW_OK);
    pass(10);
    CHECK(new.calls == 4u && suspend_result == KW_EBUSY && COUNT_OF_CLOCK == 1u && kw_pm_suspend() == KW_OK);
    /* the clock is refused at the resume: the driver has no enable that it could give back */
    CLOCK_DATA->count[CLOCK] = CLOCK_DATA->own[CLOCK] = 255u;
    CHECK(kw_pm_resume() != 0 && !kw_dev_is_ready(TM));
    kw_drv_xtimer.remove(TM);
    CHECK(COUNT_OF_CLOCK == 255u && DATA->on == 0u);
}

/* remove() of a built-in driver runs only when the interrupt controller has refused the line; here it is asked directly. */
static void test_remove(void)
{
    CHECK(world(0) == 0);
    CHECK(kw_hwtimer_set_periodic(TM, 100, note, &new) == KW_OK);
    kw_drv_xtimer.remove(TM);
    CHECK(COUNT_OF_CLOCK == 0u && DATA->cb == NULL && DATA->on == 0u);
    kw_drv_xtimer.remove(TM);                   /* as after a resume that has failed */
    CHECK(COUNT_OF_CLOCK == 0u);
    pass(500);
    CHECK(new.calls == 0u);
}

static void die(void *arg) { hw.f.mode = arg == NULL ? KW_REGFILE_DEAD : KW_REGFILE_FROZEN; }

/* The hardware dies or sticks after access n of a whole use: every call returns, the lock is free. */
static void test_dead_hardware(void)
{
    uint32_t n, how, key;

    for (how = 0; how < 2u; how++)
        for (n = 1; n < 45u; n++) {
            CHECK(world(0) == 0);
            kw_sim_at_access(n, die, how == 0u ? NULL : &hw);
            CHECK(kw_hwtimer_set_alarm(TM, 5, note, &new) == KW_OK);
            pass(10);
            CHECK(kw_hwtimer_set_periodic(TM, 20, note, &new) == KW_OK);
            pass(40);
            CHECK(kw_hwtimer_cancel_alarm(TM) == KW_OK);
            (void)kw_hwtimer_read(TM);
            CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && COUNT_OF_CLOCK == 1u);
            key = kw_spin_lock(&DATA->lock);
            kw_spin_unlock(&DATA->lock, key);
            CHECK(kw_sim_violations == 0u);
        }
}

static void spurious(void *arg) { (void)arg; kw_sim_irq_raise(KW_DT_TM0_IRQ); }

/* The line fires without a cause at every place: the handler finds nothing and changes nothing. */
static void test_spurious(void)
{
    uint32_t n;

    for (n = 1; n < 30u; n++) {
        CHECK(world(0) == 0);
        kw_sim_at_access(n, spurious, NULL);
        CHECK(kw_hwtimer_set_alarm(TM, 100, note, &old) == KW_OK && kw_hwtimer_set_alarm(TM, 200, note, &new) == KW_OK);
        pass(250);
        CHECK(old.calls == 0u && new.calls == 1u && new.at[0] == 200u);
        CHECK(kw_hwtimer_set_alarm(TM, 300, note, &old) == KW_OK && kw_hwtimer_cancel_alarm(TM) == KW_OK);
        pass(100);
        CHECK(old.calls == 0u && kw_sim_violations == 0u);
    }
}

/* ---- conversion ---- */
static uint32_t fake_hz;
static uint32_t fake_freq(const struct kw_device *dev) { (void)dev; return fake_hz; }
static const struct kw_timer_ops fake_api = { .get_freq = fake_freq };
static struct kw_devstate fake_state = { .state = KW_DEV_READY };
static const struct kw_device fake = { .api = &fake_api, .state = &fake_state };

static uint32_t counts(uint32_t hz, uint32_t us)
{
    fake_hz = hz;
    return kw_hwtimer_us_to_counts(&fake, us);
}

static uint32_t draw(void)                      /* numbers of every size */
{
    static uint64_t x = 88172645463325252ull;

    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return (uint32_t)x >> ((uint32_t)(x >> 40) & 31u);
}

static void test_us_to_counts(void)
{
    uint32_t i, wrong = 0;

    CHECK(counts(1000000u, 1000000u) == 1000000u && counts(32768u, 1000000u) == 32768u && counts(32768u, 1u) == 1u);
    CHECK(counts(3000000u, 0xFFFFFFFFu) == 0x7FFFFFFFu && counts(999999u, 999999u) == 999999u);
    CHECK(counts(0xFFFFFFFFu, 0u) == 0u && counts(0u, 0xFFFFFFFFu) == 0u && counts(0xFFFFFFFFu, 0xFFFFFFFFu) == 0x7FFFFFFFu);
    CHECK(counts(1000000u, 0x7FFFFFFFu) == 0x7FFFFFFFu && counts(1000000u, 0x7FFFFFFEu) == 0x7FFFFFFEu);
    for (i = 0; i < 1000000u; i++) {
        uint32_t hz = draw(), us = draw();
        uint64_t exact = ((uint64_t)hz * us + 999999u) / 1000000u;

        wrong += counts(hz, us) != (exact > 0x7FFFFFFFu ? 0x7FFFFFFFu : (uint32_t)exact);
    }
    CHECK(wrong == 0u);
}

/* ---- modules ---- */
static int mod_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
static uint32_t mod_read(const struct kw_device *dev) { (void)dev; return 77u; }
static int mod_set(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    (void)dev; (void)count; (void)cb; (void)arg;
    return KW_OK;
}
static int mod_cancel(const struct kw_device *dev) { (void)dev; return KW_OK; }
static const struct kw_timer_ops mod_api = {
    .read = mod_read, .get_freq = mod_read, .set_alarm = mod_set, .cancel_alarm = mod_cancel,
};
static const struct kw_timer_ops mod_half_api = { .read = mod_read, .get_freq = mod_read, .set_alarm = mod_set };
static const struct kw_driver mod_drv = { .probe = mod_probe, .api = &mod_api };
static const struct kw_driver mod_half = { .probe = mod_probe, .api = &mod_half_api };

static void test_loadable_driver(void)
{
    const struct kw_device *mod = &kw_dev_mod0;

    CHECK(world(0) == 0);
    CHECK(kw_dev_get(mod) == KW_ENODEV && kw_hwtimer_set_alarm(mod, 0, note, NULL) == KW_ENODEV);
    CHECK(kw_hwtimer_cancel_alarm(mod) == KW_ENODEV && kw_hwtimer_set_periodic(mod, 5, note, NULL) == KW_ENODEV);
    CHECK(kw_timer_driver_register(&mod_half, KW_DT_COMPAT_TIMMOD) == KW_EINVAL);           /* cancel_alarm is mandatory */
    CHECK(kw_timer_driver_register(&mod_drv, KW_DT_COMPAT_TIMMOD) == KW_OK && kw_hwtimer_read(mod) == 77u);
    CHECK(kw_hwtimer_set_periodic(mod, 5, note, NULL) == KW_ENOTSUP);
    CHECK(kw_timer_mod_set_periodic(mod, 5, note, NULL) == KW_ENOTSUP);
    CHECK(kw_driver_unregister(&mod_drv) == KW_OK && kw_hwtimer_set_alarm(mod, 0, note, NULL) == KW_ENODEV);
}

/* A callback of the "module" whose code is this one function. Its last statement is the call that sets the next alarm. */
static uint32_t in_module;
static void module_cb(void *arg)
{
    in_module++;
    (void)kw_timer_mod_set_alarm(TM, xtimer_model_count(&hw) + 10u, module_cb, arg);
}

static void test_module_alarm(void)
{
    uintptr_t lo = (uintptr_t)module_cb & ~(uintptr_t)3, hi = lo + 8u;

    CHECK(world(0) == 0);
    kw_stub_module(0, (const void *)lo, (const void *)hi);
    in_module = 0;
    CHECK(kw_timer_mod_set_alarm(TM, 10, NULL, NULL) == KW_EINVAL && kw_timer_mod_set_periodic(TM, 10, NULL, NULL) == KW_EINVAL);
    CHECK(kw_timer_mod_set_alarm(TM, 10, module_cb, NULL) == KW_EPERM && kw_timer_mod_set_periodic(TM, 10, module_cb, NULL) == KW_EPERM);
    CHECK(DATA->cb == NULL && kw_dev_get_from(TM, (const void *)lo) == KW_OK);
    CHECK(kw_timer_mod_set_alarm(TM, 10, note, &old) == KW_EPERM);          /* a callback that is not the module's */
    CHECK(kw_timer_mod_set_alarm(TM, 10, module_cb, NULL) == KW_OK);
    pass(105);
    CHECK(in_module == 10u);
    CHECK(kw_dev_cb_purge(lo, hi) == 1u && DATA->cb == NULL);
    pass(100);
    CHECK(in_module == 10u && kw_dev_cb_purge(lo, hi) == 0u);
    CHECK(kw_timer_mod_set_periodic(TM, 10, module_cb, NULL) == KW_OK && kw_dev_cb_purge(lo, hi) == 1u);
    pass(100);
    CHECK(in_module == 10u && kw_dev_purge(lo, hi) == 1u && TM->state->refs == 0u);
    kw_stub_module(0, NULL, NULL);
    CHECK(kw_sim_violations == 0u);
}

/* An unload on another core takes the mark back and cancels between the mark and the alarm of a call; the driver of mod0
 * stands for that core. purged: 1: a pass of the unload, 2: its end, too. */
static uint32_t purged, armed;
static uintptr_t mod_lo, mod_hi;
static int late_set(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    (void)dev; (void)count; (void)cb; (void)arg;
    if (purged != 0u)
        CHECK(kw_dev_cb_purge(mod_lo, mod_hi) == 1u);
    if (purged == 2u)
        CHECK(kw_dev_cb_purge(mod_lo, mod_hi) == 0u && kw_dev_purge(mod_lo, mod_hi) == 1u);
    armed = 1;
    return KW_OK;
}
static int late_cancel(const struct kw_device *dev) { (void)dev; armed = 0; return KW_OK; }
static const struct kw_timer_ops late_api = {
    .read = mod_read, .get_freq = mod_read, .set_alarm = late_set, .cancel_alarm = late_cancel, .set_periodic = late_set,
};
static const struct kw_driver late_drv = { .probe = mod_probe, .api = &late_api };

static void test_module_alarm_against_unload(void)
{
    const struct kw_device *mod = &kw_dev_mod0;
    uint32_t how;
    int r;

    mod_lo = (uintptr_t)module_cb & ~(uintptr_t)3;
    mod_hi = mod_lo + 8u;
    CHECK(world(0) == 0 && kw_timer_driver_register(&late_drv, KW_DT_COMPAT_TIMMOD) == KW_OK);
    kw_stub_module(0, (const void *)mod_lo, (const void *)mod_hi);
    for (how = 0; how < 4u; how++) {
        purged = 1u + how / 2u;
        armed = 0;
        CHECK(kw_dev_get_from(mod, (const void *)mod_lo) == KW_OK);
        r = how % 2u == 0u ? kw_timer_mod_set_alarm(mod, 10, module_cb, NULL) : kw_timer_mod_set_periodic(mod, 10, module_cb, NULL);
        purged = 0;
        if (how < 2u) {
            CHECK(r == KW_OK && armed == 1u && kw_dev_cb_purge(mod_lo, mod_hi) == 1u && armed == 0u);       /* the next pass finds it */
            CHECK(kw_dev_cb_purge(mod_lo, mod_hi) == 0u && kw_dev_purge(mod_lo, mod_hi) == 1u);
        } else {
            CHECK(r == KW_EPERM && armed == 0u);        /* no pass comes any more */
        }
        CHECK(mod->state->refs == 0u);
    }
    kw_stub_module(0, NULL, NULL);
    CHECK(kw_driver_unregister(&late_drv) == KW_OK && kw_sim_violations == 0u);
}

int main(void)
{
    static const struct { const char *name; void (*fn)(void); } tests[] = {
#define T(fn) { #fn, fn }
        T(test_probe), T(test_alarm), T(test_passed), T(test_near), T(test_replaced_on_the_way), T(test_wrap),
        T(test_replace_and_cancel), T(test_periodic), T(test_short_period), T(test_suspend), T(test_remove),
        T(test_dead_hardware), T(test_spurious), T(test_us_to_counts), T(test_loadable_driver), T(test_module_alarm),
        T(test_module_alarm_against_unload),
    };
    uint32_t i;

    for (i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        tests[i].fn();
        if (kw_sim_violations != 0u)
            printf("%s: %s\n", tests[i].name, kw_sim_last_violation());
        CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
