/* Driver for the placeholder watchdog: see xwdt.h. One lock protects registers and state; it also keeps a feed from a
 * handler or another core out of the two writes that stop the watchdog.
 * 임시 워치독 드라이버(xwdt.h 참고). 락 하나로 레지스터와 상태를 보호한다. 워치독을 멈추는 두 번의 쓰기 사이에 핸들러나 다른
 * 코어가 갱신하는 것도 막는다. */
#include "watchdog/xwdt.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xwdt.h>

/* Functions take the base address once: in a register the compiler keeps it across the accesses.
 * 함수마다 시작 주소를 한 번만 받는다. 컴파일러가 여러 번 접근하는 동안 레지스터에 유지한다. */
static uintptr_t base_of(const struct kw_device *dev) { return ((const struct xwdt_cfg *)dev->cfg)->res.base; }
static uint32_t rd(uintptr_t base, uint32_t off) { return kw_reg_read32(base + off); }
static void wr(uintptr_t base, uint32_t off, uint32_t val) { kw_reg_write32(base + off, val); }

static int running(uintptr_t base) { return (rd(base, XWDT_CTRL) & XWDT_CTRL_EN) != 0u; }

/* ---- lock held, clock of the registers on ----
 * 락을 잡고 레지스터 클록을 켠 상태 */

static void load_set(const struct kw_device *dev, uint32_t load)
{
    uintptr_t base = base_of(dev);
    struct xwdt_data *d = dev->data;

    d->load = (uint16_t)load;
    wr(base, XWDT_LOAD, load);
    if (running(base))
        wr(base, XWDT_FEED, XWDT_FEED_VALUE);
}

static uint32_t load_of(uint32_t ms) { return (ms + XWDT_LOAD_MS - 1u) / XWDT_LOAD_MS; }

static void go(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    const struct xwdt_data *d = dev->data;

    if (d->load == 0u)                  /* probe() has left the watchdog of a trial alone
                                         * probe()가 시험 부팅의 워치독을 건드리지 않았다. */
        load_set(dev, load_of(cfg->timeout_ms));
    wr(base, XWDT_CTRL, XWDT_CTRL_EN);
    wr(base, XWDT_FEED, XWDT_FEED_VALUE);
}

static int halt(uintptr_t base)
{
    if (!running(base))
        return KW_OK;
    wr(base, XWDT_KEY, XWDT_KEY_VALUE);
    wr(base, XWDT_CTRL, 0u);
    return running(base) ? KW_ENOTSUP : KW_OK;
}

/* ---- operations ----
 * 연산 */

static int xwdt_start(const struct kw_device *dev)
{
    struct xwdt_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int r = kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;

    if (r == KW_OK)
        go(dev);
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static int xwdt_feed(const struct kw_device *dev)
{
    struct xwdt_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int r = kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;

    if (r == KW_OK)
        wr(base_of(dev), XWDT_FEED, XWDT_FEED_VALUE);
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static int xwdt_set_timeout(const struct kw_device *dev, uint32_t ms)
{
    struct xwdt_data *d = dev->data;
    uint32_t key;
    int r;

    if (ms == 0u || ms > XWDT_LOAD_MAX * XWDT_LOAD_MS)
        return KW_EINVAL;
    key = kw_drv_spin_lock(&d->lock);
    r = kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;
    if (r == KW_OK)
        load_set(dev, load_of(ms));
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static int xwdt_stop(const struct kw_device *dev)
{
    struct xwdt_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int r = kw_dev_is_ready(dev) ? halt(base_of(dev)) : KW_ENODEV;

    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

static uint32_t xwdt_get_timeout(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;
    const struct xwdt_data *d = dev->data;

    if (!kw_dev_is_ready(dev))
        return 0;
    return (d->load != 0u ? d->load : load_of(cfg->timeout_ms)) * XWDT_LOAD_MS;     /* 0: what start() will put in force
         * 0이면 start()가 적용할 값 */
}

/* A register for the two queries: under the lock, because suspend() switches the clock of the registers off.
 * 두 조회에 쓸 레지스터 하나. suspend()가 레지스터 클록을 끄므로 락을 잡고 읽는다. */
static uint32_t query(const struct kw_device *dev, uint32_t off)
{
    struct xwdt_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    uint32_t v = kw_dev_is_ready(dev) ? rd(base_of(dev), off) : 0u;

    kw_drv_spin_unlock(&d->lock, key);
    return v;
}

static uint32_t xwdt_time_left(const struct kw_device *dev) { return query(dev, XWDT_COUNT); }

static uint32_t xwdt_status(const struct kw_device *dev)
{
    return ((query(dev, XWDT_CTRL) & XWDT_CTRL_EN) != 0u ? KW_WDT_ST_RUNNING : 0u) |
           ((query(dev, XWDT_CAUSE) & XWDT_CAUSE_WDT) != 0u ? KW_WDT_ST_RESET_CAUSE : 0u);
}

/* ---- life cycle ----
 * 수명 주기 */

int xwdt_hw_init(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;
    struct xwdt_data *d = dev->data;
    uint32_t key;
    int r = kw_clk_enable(&cfg->res.clk);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->lock);
    if (d->load != 0u || !kw_wdt_trial_hold() || !running(cfg->res.base))
        load_set(dev, d->load != 0u ? d->load : load_of(cfg->timeout_ms));
    kw_drv_spin_unlock(&d->lock, key);
    return KW_OK;
}

/* probe() and resume(). The zeroed data is a free lock, "no time-out was set" and "it did not run".
 * probe()와 resume()용. 0으로 초기화한 데이터는 락이 풀려 있고 제한 시간을 설정한 적이 없으며 동작하지 않았다는 뜻이다. */
static int xwdt_resume(const struct kw_device *dev)
{
    struct xwdt_data *d = dev->data;
    uint32_t key;
    int r = xwdt_hw_init(dev);

    key = kw_drv_spin_lock(&d->lock);
    d->on = r == KW_OK;
    if (r == KW_OK && d->resume_start != 0u)
        go(dev);
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

/* Refuses if the watchdog runs and cannot be stopped: it would reset the sleeping chip.
 * 워치독이 동작 중이고 멈출 수 없으면 거부한다. 잠든 칩을 리셋할 수 있기 때문이다. */
static int xwdt_suspend(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;
    struct xwdt_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);
    int r = KW_EBUSY, ran;

    if (!kw_wdt_trial_hold()) {
        ran = running(cfg->res.base);
        if (halt(cfg->res.base) == KW_OK) {
            d->resume_start = (uint8_t)ran;
            d->on = 0;
            (void)kw_clk_disable(&cfg->res.clk);
            r = KW_OK;
        }
    }
    kw_drv_spin_unlock(&d->lock, key);
    return r;
}

/* Leaves a watchdog that runs alone: whoever removes its driver has to bring the next one in time.
 * 동작 중인 워치독은 그대로 둔다. 드라이버를 제거하는 쪽에서 다음 드라이버를 제때 준비해야 한다. */
static void xwdt_remove(const struct kw_device *dev)
{
    const struct xwdt_cfg *cfg = dev->cfg;
    struct xwdt_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->lock);

    if (d->on != 0u)
        (void)kw_clk_disable(&cfg->res.clk);
    d->on = d->resume_start = 0;
    kw_drv_spin_unlock(&d->lock, key);
}

const struct kw_watchdog_ops xwdt_api = {
    .start = xwdt_start, .feed = xwdt_feed, .set_timeout = xwdt_set_timeout, .stop = xwdt_stop,
    .get_timeout = xwdt_get_timeout, .time_left = xwdt_time_left, .status = xwdt_status,
};

const struct kw_driver kw_drv_xwdt = {
    .probe = xwdt_resume, .remove = xwdt_remove, .suspend = xwdt_suspend, .resume = xwdt_resume, .api = &xwdt_api,
};
