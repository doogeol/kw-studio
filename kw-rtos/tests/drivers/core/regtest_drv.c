/* Driver of the synthetic test IP. It follows every rule of doc/drivers.md; the rule numbers below are those.
 * 가상 테스트 IP의 드라이버다. doc/drivers.md의 모든 규칙을 따르며 아래 규칙 번호는 해당 문서의 번호다. */
#include "regtest.h"

/* Hardware bring-up for probe and resume: may run again and again, touches the hardware only.
 * probe와 resume용 하드웨어 가동 절차다. 반복 실행할 수 있고 하드웨어만 건드린다. */
static int regtest_hw_init(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;

    if (kw_reg_read32(cfg->res.base + RT_ID) != RT_ID_VALUE)
        return KW_ENODEV;           /* not the expected IP: not an error / 예상한 IP가 아니며 오류로 보지 않는다. */
    kw_reg_write32(cfg->res.base + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
    kw_reg_write32(cfg->res.base + RT_CTRL,
                   RT_CTRL_EN | RT_CTRL_IRQ_EN | KW_FIELD_PREP(RT_CTRL_DELAY, cfg->delay));
    return KW_OK;
}

static int regtest_isr(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);      /* rule 5: from reading the cause ...
                                                         * 규칙 5에 따라 원인을 읽을 때부터 잠근다. */
    uint32_t st = kw_reg_read32(cfg->res.base + RT_STATUS) & (RT_STATUS_DONE | RT_STATUS_ERR);

    if (st != 0u) {
        kw_reg_write32(cfg->res.base + RT_STATUS, st);  /* write 1 to clear: exactly the bits seen
                                                         * 1을 써서 읽은 비트만 정확히 지운다. */
        d->irqs++;
        if (st & RT_STATUS_ERR)
            d->error = 1;
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);              /* ... until after the wake-up / 깨우기가 끝난 뒤까지 잠금을 유지한다. */
    return st != 0u;                /* 0: nothing to do: the core counts these / 0이면 처리할 일이 없다. 코어가 이를 센다. */
}

static int regtest_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    int r;

    if (!kw_dev_is_ready(dev))              /* rule 6, before the lock: probe() may never have run and created it
                                             * 규칙 6에 따라 잠금 전에 확인한다. probe()가 실행되지 않아 잠금이 생성되지 않았을
                                             * 수 있다. */
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (!kw_dev_is_ready(dev)) {            /* and under it: suspend and remove take it too
                                             * suspend와 remove도 같은 잠금을 잡으므로 잠금 안에서도 확인한다. */
        kw_drv_mutex_unlock(&d->lock);
        return KW_ENODEV;
    }
    d->error = 0;
    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_update32(cfg->res.base + RT_CTRL, RT_CTRL_START | RT_CTRL_DMA_RX | RT_CTRL_DMA_TX,
                    (ctrl & (RT_CTRL_DMA_RX | RT_CTRL_DMA_TX)) | RT_CTRL_START);
    r = kw_drv_wait(&d->wait, dev, regtest_isr, timeout_us);
    if (r == KW_OK && d->error)
        r = KW_EIO;
    if (r != KW_OK) {
        /* Rule 7. Time-out or error: stop the operation and take its interrupt cause away, under
         * the handler's lock: a handler that is running has finished, one that comes later finds
         * nothing, so no late completion can end the NEXT wait.
         * 규칙 7이다. 시간 초과나 오류가 나면 핸들러 잠금을 잡고 작업을 멈춘 뒤 인터럽트 원인을 지운다. 실행 중이던 핸들러는
         * 이미 끝났고 나중에 온 핸들러는 처리할 것이 없다. 늦은 완료로 다음 대기가 끝날 수 없다. */
        uint32_t key = kw_drv_spin_lock(&d->irq_lock);

        kw_reg_clear32(cfg->res.base + RT_CTRL, RT_CTRL_EN);
        kw_reg_write32(cfg->res.base + RT_STATUS, RT_STATUS_DONE | RT_STATUS_ERR);
        kw_reg_set32(cfg->res.base + RT_CTRL, RT_CTRL_EN);
        kw_drv_spin_unlock(&d->irq_lock, key);
    }
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int regtest_probe(const struct kw_device *dev)
{
    struct regtest_data *d = dev->data;

    kw_drv_mutex_init(&d->lock);            /* locks are created once, here, never in resume
                                             * 잠금은 여기서 한 번만 만든다. resume에서는 만들지 않는다. */
    return regtest_hw_init(dev);            /* the core switches the interrupt line on afterwards
                                             * 이후 코어가 인터럽트 선을 켠다. */
}

static void regtest_remove(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;

    if (kw_drv_mutex_lock(&d->lock) == KW_OK) {     /* rule 6: waits for an operation in progress
                                                     * 규칙 6에 따라 진행 중인 작업을 기다린다. */
        kw_reg_write32(cfg->res.base + RT_CTRL, 0u);
        kw_drv_mutex_unlock(&d->lock);
    }
}

/* One FIFO access under the lock of the device; one of the two pointers is NULL.
 * 장치 잠금을 잡고 FIFO에 한 번 접근한다. 두 포인터 중 하나는 NULL이다. */
static int regtest_fifo(const struct kw_device *dev, const void *out, void *in, uint32_t words)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (!kw_dev_is_ready(dev))
        r = KW_ENODEV;
    else if (out != NULL)
        kw_reg_write_rep32(cfg->res.base + RT_DATA, out, words);
    else
        kw_reg_read_rep32(cfg->res.base + RT_DATA, in, words);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int regtest_put(const struct kw_device *dev, const void *buf, uint32_t words) { return regtest_fifo(dev, buf, NULL, words); }
static int regtest_get(const struct kw_device *dev, void *buf, uint32_t words) { return regtest_fifo(dev, NULL, buf, words); }

static int regtest_suspend(const struct kw_device *dev)
{
    const struct regtest_cfg *cfg = dev->cfg;
    struct regtest_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);    /* waits for an operation in progress / 진행 중인 작업을 기다린다. */

    if (r < 0)
        return r;
    if (kw_reg_read8(cfg->res.base + RT_BUSY8) & 1u)
        r = KW_EBUSY;                       /* started behind the driver's back: refuse
                                             * 드라이버 모르게 시작된 작업이므로 거부한다. */
    else
        kw_reg_clear32(cfg->res.base + RT_CTRL, RT_CTRL_EN | RT_CTRL_IRQ_EN);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

const struct kw_test_ops regtest_api = { .run = regtest_run, .put = regtest_put, .get = regtest_get };     /* rule 12 / 규칙 12 */

const struct kw_driver kw_drv_regtest = {
    .isr = regtest_isr, .probe = regtest_probe, .remove = regtest_remove,
    .suspend = regtest_suspend, .resume = regtest_hw_init,
    .api = &regtest_api,
};

/* ---- the class core of class "test" ----------------------------------------
 * "test" 클래스의 클래스 코어 */
#if KW_CFG_MODULES
extern inline __typeof__(kw_test_run) kw_test_run;      /* the real functions, which a module calls / 모듈이 호출하는 실제 함수 */
extern inline __typeof__(kw_test_put) kw_test_put;
extern inline __typeof__(kw_test_get) kw_test_get;
#endif
#if KW_CFG_DRIVER_MODULES
int kw_test_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
#endif
