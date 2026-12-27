/* Driver of the test host "kw,sim-mmcpart": a device of class mmc that is ready and does nothing.
 * 테스트 호스트 "kw,sim-mmcpart"의 드라이버다. 준비 상태이며 아무 동작도 하지 않는 mmc 클래스 장치다. */
#include <kw/drivers/mmc.h>
#include <kw/dtcfg/mmcpart.h>

static int mmcpart_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int mmcpart_request(const struct kw_device *dev, struct kw_mmc_req *req) { (void)dev; (void)req; return KW_EIO; }
static int mmcpart_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios) { (void)dev; (void)ios; return KW_EIO; }
static int mmcpart_card_busy(const struct kw_device *dev) { (void)dev; return KW_EIO; }

const struct kw_mmc_ops mmcpart_api = {
    .request = mmcpart_request, .set_ios = mmcpart_set_ios, .card_busy = mmcpart_card_busy,
};
const struct kw_driver kw_drv_mmcpart = { .probe = mmcpart_probe, .api = &mmcpart_api };
