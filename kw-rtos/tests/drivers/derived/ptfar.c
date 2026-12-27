/* Driver of the far port of test_drv_derived.c. Its operation returns 200 + the number of the port.
 * test_drv_derived.c의 먼 포트용 드라이버다. 연산 결과는 200 + 포트 번호다. */
#include "../core/regtest.h"
#include <kw/dtcfg/ptfar.h>
#include "ports.h"

uint32_t ptfar_interrupts;

static int ptfar_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    const struct ptfar_cfg *cfg = dev->cfg;

    (void)ctrl; (void)timeout_us;
    return kw_dev_is_ready(dev) ? 200 + cfg->number : KW_ENODEV;
}

static int ptfar_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int ptfar_isr(const struct kw_device *dev) { (void)dev; ptfar_interrupts++; return 1; }

const struct kw_test_ops ptfar_api = { .run = ptfar_run };
const struct kw_driver kw_drv_ptfar = { .isr = ptfar_isr, .probe = ptfar_probe, .api = &ptfar_api };
