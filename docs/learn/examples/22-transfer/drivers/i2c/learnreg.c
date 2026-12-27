/* 실습 전용. 주소 0x48에 달린 가상 센서의 0번 레지스터만 읽는다. */
#include "learnreg.h"

static int read_reg(const struct kw_device *dev, uint16_t addr,
                    const struct kw_i2c_msg *m, uint32_t n)
{
    (void)dev;
    if (addr != 0x48)
        return KW_ENODEV;
    if (n != 2 || m[0].flags != KW_I2C_M_WRITE || m[0].len != 1 || m[0].buf[0] != 0 ||
        m[1].flags != KW_I2C_M_READ || m[1].len != 2)
        return KW_EIO;
    m[1].buf[0] = 0x01;
    m[1].buf[1] = 0x2c;
    return KW_OK;
}

static int speed(const struct kw_device *dev, uint32_t hz)
{
    (void)dev;
    return hz == 100000 ? KW_OK : KW_EINVAL;
}

static int probe(const struct kw_device *dev)
{
    return kw_i2c_bus_init(dev, 100000, 0, 2, 2);
}

static int suspend(const struct kw_device *dev)
{
    int r = kw_i2c_bus_lock(dev);
    if (r == KW_OK)
        kw_i2c_bus_unlock(dev);
    return r;
}

static void remove_bus(const struct kw_device *dev) { (void)suspend(dev); }

const struct kw_i2c_ops learnreg_api = { .xfer = read_reg, .set_speed = speed };
const struct kw_driver kw_drv_learnreg = {
    .probe = probe, .suspend = suspend, .remove = remove_bus, .api = &learnreg_api
};
