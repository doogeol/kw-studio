/* For a test of a host controller: the operations of its table with commands and bus conditions of the test's own. They go through the
 * door of the class (drivers/mmc/mmc_owner.h), which lets every command pass here (kw_mmc_door_plain), and take the lock of the
 * host for the time of the call unless the caller holds it. What the door refuses is tested in test_mmc_door.c.
 * 호스트 컨트롤러를 시험하기 위해 테스트 자체의 명령과 버스 조건으로 호스트 표의 연산을 실행한다. 클래스의
 * 진입점(drivers/mmc/mmc_owner.h)을 거치며 여기서는 모든 명령을 통과시킨다(kw_mmc_door_plain). 호출자가 호스트 잠금을 잡지
 * 않았으면 호출하는 동안 잠금을 잡는다. 진입점이 거부하는 경우는 test_mmc_door.c에서 시험한다. */
#ifndef MMC_DOOR_H
#define MMC_DOOR_H

#include "devicetree_generated.h"
#include <kw/drivers/mmc.h>
#include "mmc/mmc_owner.h"
#include "mmc_life.h"

/* 1: the lock was taken here; 0: the caller has it; or the error. A device that the test has made at run time gets the spare row.
 * 1이면 여기서 잠금을 잡았고 0이면 호출자가 잡고 있다. 그 외에는 오류다. 실행 중 테스트가 만든 장치는 예비 행을 사용한다. */
static inline int door_enter(const struct kw_device *dev)
{
    const struct kw_mmc_host *h = dev->data;
    uint32_t i, known = 0;
    int r;

    for (i = 0; i < KW_DT_MMC_HOSTS; i++)
        known |= kw_mmc_hosts[i] == dev;
    if (known == 0u)
        kw_mmc_test_host = dev;
    if (h->lock.nest != 0u && h->lock.owner == kw_thread_self())
        return 0;
    r = kw_mmc_host_lock(dev);
    return r == KW_OK ? 1 : r;
}

static inline int door_leave(const struct kw_device *dev, int mine, int r)
{
    if (mine == 1)
        kw_mmc_host_unlock(dev);
    return r;
}

static inline int door_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    int mine = door_enter(dev);

    kw_mmc_door_plain = 1;
    return mine < 0 ? mine : door_leave(dev, mine, kw_mmc_owner_request(dev, req));
}

static inline int door_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    int mine = door_enter(dev);

    return mine < 0 ? mine : door_leave(dev, mine, kw_mmc_owner_set_ios(dev, ios));
}

static inline int door_hw_reset(const struct kw_device *dev)
{
    int mine = door_enter(dev);

    return mine < 0 ? mine : door_leave(dev, mine, kw_mmc_owner_hw_reset(dev));
}

static inline int door_busy(const struct kw_device *dev) { return kw_mmc_owner_busy(dev); }

#endif /* MMC_DOOR_H / MMC_DOOR_H 헤더 가드 끝 */
