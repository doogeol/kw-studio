/* TEST drivers: the two kinds of controllers that lack one of the two operations of class "spi", made of the model
 * controller. "spiplain" has transfer only; "spimemonly" runs whole memory commands only. Their configuration has the
 * members of struct xspi_cfg, so the operations of xspi run on their devices.
 * 모델 컨트롤러로 만든 테스트 드라이버 두 종류다. 각각 spi 클래스의 두 연산 중 하나가 없다. spiplain은 전송만 지원하고
 * spimemonly는 메모리 명령 전체만 실행한다. 설정에 struct xspi_cfg와 같은 멤버가 있으므로 이 장치에서도 xspi 연산이 동작한다. */
#include <kw/dtcfg/spimemonly.h>
#include <kw/dtcfg/spiplain.h>
#include <kw/dtcfg/xspi.h>
#include "spi/xspi.h"

_Static_assert(sizeof(struct spiplain_cfg) == sizeof(struct xspi_cfg) && offsetof(struct spiplain_cfg, dma_tx_req) == offsetof(struct xspi_cfg, dma_tx_req) &&
               sizeof(struct spimemonly_cfg) == sizeof(struct xspi_cfg) && offsetof(struct spimemonly_cfg, dma_tx_req) == offsetof(struct xspi_cfg, dma_tx_req),
               "the bindings differ");

static int probe(const struct kw_device *dev) { return kw_drv_xspi.probe(dev); }
static void remove_(const struct kw_device *dev) { kw_drv_xspi.remove(dev); }
static int suspend(const struct kw_device *dev) { return kw_drv_xspi.suspend(dev); }
static int resume(const struct kw_device *dev) { return kw_drv_xspi.resume(dev); }
static int transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    return xspi_api.transfer(dev, cfg, bufs, n);
}
static int mem(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    return xspi_api.mem(dev, cfg, op);
}
static int no_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    (void)dev; (void)cfg; (void)bufs; (void)n;
    return KW_ENOTSUP;
}

const struct kw_spi_ops spiplain_api = { .transfer = transfer };
const struct kw_driver kw_drv_spiplain = {
    .probe = probe, .remove = remove_, .suspend = suspend, .resume = resume, .api = &spiplain_api,
};
const struct kw_spi_ops spimemonly_api = { .transfer = no_transfer, .mem = mem };
const struct kw_driver kw_drv_spimemonly = {
    .probe = probe, .remove = remove_, .suspend = suspend, .resume = resume, .api = &spimemonly_api,
};
