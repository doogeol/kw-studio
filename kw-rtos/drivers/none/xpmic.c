/* Driver xpmic: registers of a chip on an I2C bus. THE DEVICE IS INVENTED, see xpmic.h.
 *
 * It keeps no state and takes no lock: the class locks the bus for each transfer, and one transfer is one access.
 * xpmic 드라이버는 I2C 버스에 연결된 가상 칩의 레지스터를 다룬다(xpmic.h 참고). 상태를 보관하거나 락을 잡지 않는다. 클래스가
 * 전송마다 버스 락을 잡고 접근 한 번에 전송 한 건만 하기 때문이다. */
#include "none/xpmic.h"
#include <kw/drivers/i2c.h>
#include <kw/dtcfg/xpmic.h>

#define XPMIC_ID    0x00u           /* any value; it is read to see whether the chip answers
                                     * 칩의 응답 여부를 확인하려고 읽는 값이라 어떤 값이어도 된다. */

static int xpmic_read(const struct kw_device *dev, uint8_t reg, uint8_t *value)
{
    const struct xpmic_cfg *cfg = dev->cfg;

    return kw_i2c_write_read(cfg->bus, cfg->addr, &reg, 1u, value, 1u);
}

int xpmic_reg_read(const struct kw_device *dev, uint8_t reg, uint8_t *value)
{
    return kw_dev_is_ready(dev) ? xpmic_read(dev, reg, value) : KW_ENODEV;
}

int xpmic_reg_write(const struct kw_device *dev, uint8_t reg, uint8_t value)
{
    const struct xpmic_cfg *cfg = dev->cfg;
    uint8_t out[2] = { reg, value };

    return kw_dev_is_ready(dev) ? kw_i2c_write(cfg->bus, cfg->addr, out, sizeof out) : KW_ENODEV;
}

/* The bus was probed before: it is a provider of this device. An address that nobody acknowledges is KW_ENODEV, which the
 * driver core takes for "not fitted", no failure.
 * 이 장치에 버스를 제공하므로 버스는 앞서 probe를 마쳤다. 아무도 ACK하지 않는 주소면 KW_ENODEV다. 드라이버 코어는 이를 고장이
 * 아니라 장치가 장착되지 않은 것으로 본다. */
static int xpmic_probe(const struct kw_device *dev)
{
    uint8_t id;

    return xpmic_read(dev, XPMIC_ID, &id);
}

const struct kw_driver kw_drv_xpmic = {
    .probe = xpmic_probe,
};
