/* A function of the life cycle of an eMMC host called by a test, in the state in which the driver core calls it (drivers/core/
 * kw_device.c). In every other one it is refused: kw_mmc_life() in drivers/mmc/mmc_owner.h. The state is afterwards what it was.
 * 드라이버 코어(drivers/core/kw_device.c)가 호출할 때와 같은 상태에서 테스트가 eMMC 호스트 수명 주기 함수를 호출한다. 그 외
 * 상태에서는 drivers/mmc/mmc_owner.h의 kw_mmc_life()가 거부한다. 호출 뒤 상태는 원래대로 돌아간다. */
#ifndef MMC_LIFE_H
#define MMC_LIFE_H

#include <kw/device.h>

/* fn: probe, resume, or kw_emmc_attach.
 * fn은 probe, resume 또는 kw_emmc_attach다. */
static inline int life_start(const struct kw_device *dev, int (*fn)(const struct kw_device *dev))
{
    const uint8_t was = dev->state->state;
    int r;

    dev->state->state = KW_DEV_STARTING;
    r = fn(dev);
    dev->state->state = was;
    return r;
}

static inline void life_remove(const struct kw_device *dev)
{
    const uint8_t was = dev->state->state;

    dev->state->state = KW_DEV_STOPPING;
    dev->drv->remove(dev);
    dev->state->state = was;
}

#endif /* MMC_LIFE_H / MMC_LIFE_H 헤더 가드 끝 */
