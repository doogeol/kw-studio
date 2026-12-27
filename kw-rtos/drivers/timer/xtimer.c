/* Driver for the placeholder timer: see xtimer.h.
 *
 * One lock protects registers and state against threads, handlers and the other cores. The callback runs without it, so that
 * it can set the next alarm. MATCH is an equality: a compare value that the counter has already passed would come 2^32 counts
 * later. So whoever writes one looks at the counter afterwards and forces the match if it is too late.
 * 임시 타이머 드라이버(xtimer.h 참고). 락 하나로 스레드, 핸들러와 다른 코어의 레지스터·상태 접근을 보호한다. 콜백은 다음
 * 알람을 설정할 수 있도록 락 없이 실행한다. MATCH는 값이 같을 때만 발생하므로 카운터가 이미 지난 비교값은 2^32카운트 뒤에야
 * 다시 일치한다. 따라서 비교값을 쓴 뒤에는 카운터를 확인하고 늦었다면 강제로 일치 이벤트를 만든다. */
#include "timer/xtimer.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xtimer.h>

/* Functions take the base address once: in a register the compiler keeps it across the accesses.
 * 함수마다 시작 주소를 한 번만 받는다. 컴파일러가 여러 번 접근하는 동안 레지스터에 유지한다. */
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
 * changes nothing: the lock is held, so no handler has cleared it.
 * 카운터가 비교값에 도달했거나 지난 경우 일치 이벤트를 올린다. 락을 잡아 핸들러가 지우지 못하므로 하드웨어가 그사이에 이미
 * 올렸다면 달라지는 것은 없다. */
static void force_if_passed(uintptr_t base, uint32_t cmp)
{
    if ((int32_t)(cmp - rd(base, XTIMER_COUNT)) <= 0)
        wr(base, XTIMER_FORCE, 1u);
}

/* Why no alarm can be set now, or KW_OK. Lock held.
 * 지금 알람을 설정할 수 없는 이유 또는 KW_OK. 락을 잡은 상태다. */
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
         * passed the new one meanwhile, which is seen below. The other way round the old match could come in between.
         * 새 값을 먼저 쓴 뒤 지운다. 지금 일치했다면 이전 값 때문이거나 그사이 카운터가 새 값을 지나친 경우뿐이다. 후자는
         * 아래에서 확인한다. 거꾸로 하면 사이에 이전 값의 일치 이벤트가 올 수 있다. */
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
         * cleared here, which would lose a period: the hardware has moved CMP on by then.
         * 이전 비교값을 먼 시점으로 옮긴 뒤 일치 표시를 지운다. 이렇게 하면 여기서 새 값의 첫 일치 표시를 지우지 않는다.
         * 하드웨어는 그때 이미 CMP를 전진시켰으므로 지우면 한 주기를 잃는다. */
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
     * cancel leaves the mark of the waiting thread as it is.
     * 콜백 자신은 기다릴 것이 없다. 스레드가 기다리는 동안 콜백은 아무것도 설정할 수 없다. 콜백에서 직접 취소해도 대기 중인
     * 스레드의 표시는 남긴다. */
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

    if (d->on == 0u) {                  /* the line goes off behind suspend(): an entry that began before finds no clock
                                         * suspend() 뒤에 선을 끄므로 그전에 진입한 핸들러가 클록 없는 상태를 볼 수 있다. */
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
         * period each time, and this handler runs again until it has caught up.
         * MATCH가 켜져 있는 동안 카운터가 다음 값을 지났을 수 있다. 그러면 강제 일치로 한 번에 한 주기씩 전진하고 따라잡을
         * 때까지 핸들러를 다시 실행한다. */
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

/* probe() and resume(): the zeroed data is a free lock and "no alarm".
 * probe()와 resume()용. 0으로 초기화된 데이터는 락이 풀려 있고 알람이 없는 상태다. */
static int xtimer_start(const struct kw_device *dev)
{
    struct xtimer_data *d = dev->data;
    int r = xtimer_hw_init(dev);

    d->on = r == KW_OK;
    return r;
}

/* Stops the counter and gives the clock back. Lock held.
 * 락을 잡고 카운터를 멈춘 뒤 클록을 반납한다. */
static void halt(const struct kw_device *dev)
{
    const struct xtimer_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    struct xtimer_data *d = dev->data;

    if (d->on != 0u) {                  /* off already after a resume that has failed / resume이 실패했다면 이미 꺼져 있다. */
        wr(base, XTIMER_CTRL, 0u);
        wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);
        (void)kw_clk_disable(&cfg->res.clk);
        d->on = 0;
    }
}

/* An alarm would be late or lost.
 * 알람이 늦거나 사라질 수 있다. */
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
