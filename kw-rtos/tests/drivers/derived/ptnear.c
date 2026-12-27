/* Driver of the near port of test_drv_derived.c. Its operation returns 100 + the number of the port.
 * test_drv_derived.c의 가까운 포트용 드라이버다. 연산 결과는 100 + 포트 번호다. */
#include "../core/regtest.h"
#include <kw/dtcfg/ptnear.h>
#include "ports.h"

uint32_t ptnear_interrupts;

static int ptnear_run(const struct kw_device *dev, uint32_t ctrl, uint32_t timeout_us)
{
    const struct ptnear_cfg *cfg = dev->cfg;

    (void)ctrl; (void)timeout_us;
    return kw_dev_is_ready(dev) ? 100 + cfg->number : KW_ENODEV;
}

static int ptnear_probe(const struct kw_device *dev) { (void)dev; return KW_OK; }
static int ptnear_isr(const struct kw_device *dev) { (void)dev; ptnear_interrupts++; return 1; }

const struct kw_test_ops ptnear_api = { .run = ptnear_run };
const struct kw_driver kw_drv_ptnear = { .isr = ptnear_isr, .probe = ptnear_probe, .api = &ptnear_api };
