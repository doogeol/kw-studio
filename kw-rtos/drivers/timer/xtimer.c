/* Driver for the placeholder timer: see xtimer.h.
 *
 * One lock protects registers and state against threads, handlers and the other cores. The callback runs without it, so that
 * it can set the next alarm. MATCH is an equality: a compare value that the counter has already passed would come 2^32 counts
 * later. So whoever writes one looks at the counter afterwards and forces the match if it is too late. */
#include "timer/xtimer.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xtimer.h>

/* Functions take the base address once: in a register the compiler keeps it across the accesses. */
static uintptr_t base_of(const struct kw_device *dev) { return ((const struct xtimer_cfg *)dev->cfg)->res.base; }
static uint32_t rd(uintptr_t base, uint32_t off) { return kw_reg_read32(base + off); }
static void wr(uintptr_t base, uint32_t off, uint32_t val) { kw_reg_write32(base + off, val); }

static uint32_t xtimer_read(const struct kw_device *dev) { return rd(base_of(dev), XTIMER_COUNT); }

static uint32_t xtimer_get_freq(const struct kw_device *dev)
{
    const struct xtimer_cfg *cfg = dev->cfg;

    return kw_dev_is_ready(dev) ? kw_clk_get_rate(&cfg->res.clk) / cfg->prescale : 0u;
}

/* Raises the match for a compare value that the counter has reached or passed. If the hardware has raised it meanwhile, this
 * changes nothing: the lock is held, so no handler has cleared it. */
static void force_if_passed(uintptr_t base, uint32_t cmp)
{
    if ((int32_t)(cmp - rd(base, XTIMER_COUNT)) <= 0)
        wr(base, XTIMER_FORCE, 1u);
}

/* Why no alarm can be set now, or KW_OK. Lock held. */
static int refuse(const struct kw_device *dev)
{
    const struct xtimer_data *d = dev->data;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    return d->cancelling != 0u ? KW_EBUSY : KW_OK;
}

static int xtimer_set_alarm(const struct kw_device *dev, uint32_t count, kw_hwtimer_cb_t cb, void *arg)
{
    uintptr_t base = base_of(dev);
    struct xtimer_data *d = dev->data;
    uint32_t key;
    int r;

    if (cb == NULL)
        return KW_EINVAL;
    key = kw_drv_spin_lock(&d->lock);
    r = refuse(dev);
    if (r == KW_OK) {
        d->cb = cb;
        d->arg = arg;
        d->periodic = 0;
        wr(base, XTIMER_CTRL, XTIMER_CTRL_EN);
        /* First the new value, then the clear: a match that is set now can only belong to the old one, or the counter has
         * passed the new one meanwhile, which is seen below. The other way round the old match could come in between. */
        wr(base, XTIMER_CMP, count);
        wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
        wr(base, XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_IE);
        force_if_passed(base, count);
    }
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static int xtimer_set_periodic(const struct kw_device *dev, uint32_t period, kw_hwtimer_cb_t cb, void *arg)
{
    uintptr_t base = base_of(dev);
    struct xtimer_data *d = dev->data;
    uint32_t key;
    int r;

    if (cb == NULL || period < 2u || period > 0x7FFFFFFFu)
        return KW_EINVAL;
    key = kw_drv_spin_lock(&d->lock);
    r = refuse(dev);
    if (r == KW_OK) {
        d->cb = cb;
        d->arg = arg;
        d->periodic = 1;
        /* The old compare value goes far away before its match is cleared. The first match of the new one is then never
         * cleared here, which would lose a period: the hardware has moved CMP on by then. */
        wr(base, XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_PERIODIC);
        wr(base, XTIMER_CMP, rd(base, XTIMER_COUNT) - 1u);
        wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
        wr(base, XTIMER_PERIOD, period);
        wr(base, XTIMER_CMP, rd(base, XTIMER_COUNT) + period);
        force_if_passed(base, rd(base, XTIMER_CMP));
        wr(base, XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_PERIODIC | XTIMER_CTRL_IE);
    }
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static int xtimer_cancel_alarm(const struct kw_device *dev)
{
    uintptr_t base = base_of(dev);
    struct xtimer_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock), busy;

    if (!kw_dev_is_ready(dev)) {
        kw_drv_spin_unlock(&d->lock, key);
        return KW_ENODEV;
    }
    d->cb = NULL;
    d->periodic = 0;
    wr(base, XTIMER_CTRL, XTIMER_CTRL_EN);
    wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
    /* In the callback itself there is nothing to wait for. A thread waits, and meanwhile the callback can set nothing: its own
     * cancel leaves the mark of the waiting thread as it is. */
    busy = !kw_is_in_isr() && d->in_cb != 0u;
    if (busy != 0u)
        d->cancelling = 1;
    kw_drv_spin_unlock(&d->lock, key);
    while (busy != 0u) {
        kw_drv_udelay(1);
        key = kw_drv_spin_lock(&d->lock);
        busy = d->in_cb;
        if (busy == 0u)
            d->cancelling = 0;
        kw_drv_spin_unlock(&d->lock, key);
    }
    return KW_OK;
}

static int xtimer_isr(const struct kw_device *dev)
{
    uintptr_t base = base_of(dev);
    struct xtimer_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    kw_hwtimer_cb_t cb;
    void *arg;

    if (d->on == 0u) {                  /* the line goes off behind suspend(): an entry that began before finds no clock */
        kw_drv_spin_unlock(&d->lock, key);
        return 1;
    }
    if ((rd(base, XTIMER_STATUS) & XTIMER_STATUS_MATCH) == 0u) {
        kw_drv_spin_unlock(&d->lock, key);
        return 0;
    }
    wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
    cb = d->cb;
    arg = d->arg;
    if (d->periodic != 0u) {
        /* The counter may have passed the next value while MATCH was still set: then it moves on by a forced match, one
         * period each time, and this handler runs again until it has caught up. */
        force_if_passed(base, rd(base, XTIMER_CMP));
    } else {
        d->cb = NULL;
        wr(base, XTIMER_CTRL, XTIMER_CTRL_EN);
    }
    d->in_cb = 1;
    kw_drv_spin_unlock(&d->lock, key);
    if (cb != NULL)
        cb(arg);
    key = kw_drv_spin_lock(&d->lock);
    d->in_cb = 0;
    kw_drv_spin_unlock(&d->lock, key);
    return 1;
}

int xtimer_hw_init(const struct kw_device *dev)
{
    const struct xtimer_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r != KW_OK)
        return r;
    wr(base, XTIMER_CTRL, 0u);
    wr(base, XTIMER_PRESCALE, cfg->prescale - 1u);
    wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
    wr(base, XTIMER_CTRL, XTIMER_CTRL_EN);
    return KW_OK;
}

/* probe() and resume(): the zeroed data is a free lock and "no alarm". */
static int xtimer_start(const struct kw_device *dev)
{
    struct xtimer_data *d = dev->data;
    int r = xtimer_hw_init(dev);

    d->on = r == KW_OK;
    return r;
}

/* Stops the counter and gives the clock back. Lock held. */
static void halt(const struct kw_device *dev)
{
    const struct xtimer_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    struct xtimer_data *d = dev->data;

    if (d->on != 0u) {                  /* off already after a resume that has failed */
        wr(base, XTIMER_CTRL, 0u);
        wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
        (void)kw_clk_disable(&cfg->res.clk);
        d->on = 0;
    }
}

/* An alarm would be late or lost. */
static int xtimer_suspend(const struct kw_device *dev)
{
    struct xtimer_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int r = d->cb != NULL || d->in_cb != 0u ? KW_EBUSY : KW_OK;

    if (r == KW_OK)
        halt(dev);
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static void xtimer_remove(const struct kw_device *dev)
{
    struct xtimer_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);

    d->cb = NULL;
    d->periodic = 0;
    halt(dev);
    kw_drv_spin_unlock(&d->lock, key);
}

const struct kw_timer_ops xtimer_api = {
    .read = xtimer_read, .get_freq = xtimer_get_freq, .set_alarm = xtimer_set_alarm, .cancel_alarm = xtimer_cancel_alarm,
    .set_periodic = xtimer_set_periodic,
};

const struct kw_driver kw_drv_xtimer = {
    .isr = xtimer_isr, .probe = xtimer_start, .remove = xtimer_remove, .suspend = xtimer_suspend, .resume = xtimer_start,
    .api = &xtimer_api,
};
