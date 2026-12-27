/* Driver of the test device of qtimer.h, by the rules of doc/drivers.md.
 * doc/drivers.md의 규칙에 따른 qtimer.h 테스트 장치의 드라이버. */
#include "qtimer.h"
#include <kw/dtcfg/qtimer.h>
#include <kw/kw.h>

static uintptr_t base_of(const struct kw_device *dev) { return ((const struct qtimer_cfg *)dev->cfg)->res.base; }

static int qtimer_hw_init(const struct kw_device *dev)
{
    kw_reg_write32(base_of(dev) + QT_CTRL, 0);
    kw_reg_write32(base_of(dev) + QT_RELOAD, 0);
    kw_reg_write32(base_of(dev) + QT_INT, 1);
    return KW_OK;
}

static int qtimer_isr(const struct kw_device *dev)
{
    struct qtimer_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    int work = (kw_reg_read32(base_of(dev) + QT_INT) & 1u) != 0u && !d->deaf;

    if (work) {
        kw_reg_write32(base_of(dev) + QT_CTRL, 0);
        kw_reg_write32(base_of(dev) + QT_INT, 1);
        if (kw_is_in_isr())
            d->irqs++;
        else
            d->polls++;
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);
    return work;
}

static int qtimer_run(const struct kw_device *dev, uint32_t cycles, uint32_t timeout_us)
{
    struct qtimer_data *d = dev->data;
    uint32_t key;
    int r = kw_drv_mutex_lock(&d->lock);

    if (r < 0)
        return r;
    if (!kw_dev_is_ready(dev)) {
        kw_drv_mutex_unlock(&d->lock);
        return KW_ENODEV;
    }
    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_write32(base_of(dev) + QT_VALUE, cycles);
    kw_reg_write32(base_of(dev) + QT_CTRL, QT_CTRL_EN | QT_CTRL_IRQ_EN);
    r = kw_drv_wait(&d->wait, dev, qtimer_isr, timeout_us);
    if (r != KW_OK) {
        key = kw_drv_spin_lock(&d->irq_lock);
        (void)qtimer_hw_init(dev);
        kw_drv_spin_unlock(&d->irq_lock, key);
    }
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int qtimer_probe(const struct kw_device *dev)
{
    kw_drv_mutex_init(&((struct qtimer_data *)dev->data)->lock);
    return qtimer_hw_init(dev);
}

static void qtimer_remove(const struct kw_device *dev) { (void)qtimer_hw_init(dev); }

static int qtimer_suspend(const struct kw_device *dev)
{
    struct qtimer_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);        /* waits for an operation in progress / 진행 중인 작업을 기다린다. */

    if (r < 0)
        return r;
    (void)qtimer_hw_init(dev);
    kw_drv_mutex_unlock(&d->lock);
    return KW_OK;
}

const struct kw_test_ops qtimer_api = { .run = qtimer_run };

const struct kw_driver kw_drv_qtimer = {
    .isr = qtimer_isr, .probe = qtimer_probe, .remove = qtimer_remove,
    .suspend = qtimer_suspend, .resume = qtimer_hw_init,
    .api = &qtimer_api,
};
