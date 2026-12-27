/* A device on an SPMI bus: it knows its bus, its number and the version of the bus that it speaks from the devicetree. Its
 * probe() writes register 0x10 and reads it back.
 * SPMI 버스에 연결된 장치다. 버스, 자체 번호, 지원하는 버스 버전을 devicetree에서 가져온다. probe()가 레지스터 0x10에 쓰고
 * 다시 읽는다. */
#include <kw/drivers/spmi.h>
#include <kw/dtcfg/spmidev.h>

static int spmidev_probe(const struct kw_device *dev)
{
    const struct spmidev_cfg *cfg = dev->cfg;
    uint8_t sid = (uint8_t)(cfg->sid | ((cfg->flags & SPMIDEV_F_V1) ? KW_SPMI_SID_NOACK : 0u)), v = 0;
    int r = kw_spmi_reg_write(cfg->bus, sid, 0x10, 0x5A);

    if (r == KW_OK)
        r = kw_spmi_reg_read(cfg->bus, sid, 0x10, &v);
    return r != KW_OK || v == 0x5A ? r : KW_EIO;
}

const struct kw_driver kw_drv_spmidev = { .probe = spmidev_probe };
