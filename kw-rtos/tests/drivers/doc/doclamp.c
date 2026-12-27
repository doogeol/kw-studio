/* Driver of the lamp of doc/drivers/model.md. The hardware is INVENTED.
 * doc/drivers/model.md의 램프 드라이버다. 하드웨어는 가상이다. */
#include "doclamp.h"
#include <kw/dtcfg/doclamp.h>
#include <kw/reg.h>

/* doc:begin driver */
#define LAMP_ID     0x0u                                    /* RO: LAMP_ID_VALUE / RO 값은 LAMP_ID_VALUE다. */
#define LAMP_ID_VALUE   0x4C414D50u
#define LAMP_LEVEL  0x4u                                    /* RW / 읽기와 쓰기(RW) */

static int doclamp_set(const struct kw_device *dev, uint32_t level)
{
    const struct doclamp_cfg *cfg = dev->cfg;               /* const, from the devicetree / devicetree에서 가져온 상수 */
    struct doclamp_data *d = dev->data;                     /* RAM of this device / 이 장치의 RAM */
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if ((r = kw_drv_mutex_lock(&d->lock)) < 0)
        return r;
    if (!kw_dev_is_ready(dev))                              /* asked again under the lock that suspend takes
                                                             * suspend가 잡는 잠금 안에서 다시 확인한다. */
        r = KW_ENODEV;
    else if (level > cfg->max_level)
        r = KW_EINVAL;
    else
        kw_reg_write32(cfg->res.base + LAMP_LEVEL, level);
    kw_drv_mutex_unlock(&d->lock);
    return r;
}

static int doclamp_hw_init(const struct kw_device *dev)     /* probe and resume: the hardware only
                                                             * probe와 resume은 하드웨어만 다룬다. */
{
    const struct doclamp_cfg *cfg = dev->cfg;

    if (kw_reg_read32(cfg->res.base + LAMP_ID) != LAMP_ID_VALUE)
        return KW_ENODEV;                                   /* no such hardware: not an error
                                                             * 해당 하드웨어가 없다. 오류로 보지 않는다. */
    kw_reg_write32(cfg->res.base + LAMP_LEVEL, 0u);
    return KW_OK;
}

static int doclamp_probe(const struct kw_device *dev)
{
    kw_drv_mutex_init(&((struct doclamp_data *)dev->data)->lock);
    return doclamp_hw_init(dev);
}

static int doclamp_suspend(const struct kw_device *dev)
{
    const struct doclamp_cfg *cfg = dev->cfg;
    struct doclamp_data *d = dev->data;
    int r = kw_drv_mutex_lock(&d->lock);                    /* waits for an operation in progress / 진행 중인 작업을 기다린다. */

    if (r < 0)
        return r;
    kw_reg_write32(cfg->res.base + LAMP_LEVEL, 0u);
    kw_drv_mutex_unlock(&d->lock);
    return KW_OK;
}

static void doclamp_remove(const struct kw_device *dev) { (void)doclamp_suspend(dev); }

const struct kw_test_ops doclamp_api = { .set = doclamp_set };      /* no .get: this lamp cannot be read
     * 이 램프는 읽을 수 없어 .get이 없다. */

const struct kw_driver kw_drv_doclamp = {                   /* the life of a device; nothing of it is in the call path
                                                             * 장치의 수명 주기는 호출 경로에 포함되지 않는다. */
    .probe = doclamp_probe, .remove = doclamp_remove, .suspend = doclamp_suspend, .resume = doclamp_hw_init,
    .api = &doclamp_api,
};
/* doc:end driver */
