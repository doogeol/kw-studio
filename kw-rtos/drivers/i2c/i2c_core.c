/* Class core "i2c": the lock of a bus and the checks of a transfer. The target role is in i2c_target.c.
 * "i2c" 클래스 코어가 버스 잠금과 전송 검사를 맡는다. 타깃 역할은 i2c_target.c에 있다. */
#include <kw/drivers/i2c.h>
#include <kw/class.h>
#include <kw/kw_export.h>
#include "devicetree_generated.h"

_Static_assert(sizeof(struct kw_i2c_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");
KW_EXPORT_HEADER(i2c, "kw/drivers/i2c.h");
KW_EXPORT_RULE(i2c, "const " KW_EXPORT_CODES
               " KW_I2C_M_WRITE KW_I2C_M_READ KW_I2C_CAP_ZERO_LEN KW_I2C_CAP_RECOVER KW_I2C_TEV_START KW_I2C_TEV_RX "
               "KW_I2C_TEV_TX KW_I2C_TEV_END KW_I2C_T_ACK KW_I2C_T_HOLD KW_I2C_T_NACK KW_I2C_TF_READ KW_I2C_TF_RESTART "
               "KW_I2C_TF_GENCALL KW_I2C_END_STOP KW_I2C_END_RESTART KW_I2C_TGT_GENCALL KW_I2C_TGT_WAKE "
               "KW_I2C_TCAP_HOLD KW_I2C_TCAP_ADDR_NACK KW_I2C_TCAP_BYTE_NACK KW_I2C_TCAP_MASK KW_I2C_TCAP_GENCALL "
               "KW_I2C_TCAP_WAKE KW_I2C_TCAP_SENT");

/* ---- the lock of the bus ------------------------------------------------------------------------------
 * 버스 잠금 */
int kw_i2c_lock(const struct kw_device *bus)
{
    KW_DEVICE_REQUIRE(I2C, bus);
    struct kw_i2c_bus *b = bus->data;
    int r;

    /* Before the lock: a controller that was never probed has no mutex yet, only zeroed memory. After it: suspend() and
     * remove() take it, too, so this answer holds until the unlock.
     * 잠금 전에는 probe를 거치지 않은 컨트롤러에 mutex가 없고 메모리만 0으로 채워져 있다. 잠금을 잡은 뒤에는 suspend()와
     * remove()도 같은 잠금이 필요하므로 풀 때까지 검사 결과가 유효하다. */
    if (!kw_dev_is_ready(bus))
        return KW_ENODEV;
    r = kw_drv_mutex_lock(&b->lock);
    if (r == KW_OK && !kw_dev_is_ready(bus)) {
        kw_drv_mutex_unlock(&b->lock);
        r = KW_ENODEV;
    }
    return r;
}
KW_EXPORT(i2c, kw_i2c_lock);

void kw_i2c_unlock(const struct kw_device *bus)
{
    if (!KW_DEVICE_IS(I2C, bus))
        return;
    struct kw_i2c_bus *b = bus->data;

    kw_drv_mutex_unlock(&b->lock);
}
KW_EXPORT(i2c, kw_i2c_unlock);

/* ---- for controller drivers -----------------------------------------------------------------------------
 * 컨트롤러 드라이버용 */
int kw_i2c_bus_lock(const struct kw_device *dev)
{
    struct kw_i2c_bus *b = dev->data;

    return kw_drv_mutex_lock(&b->lock);
}

void kw_i2c_bus_unlock(const struct kw_device *dev)
{
    struct kw_i2c_bus *b = dev->data;

    kw_drv_mutex_unlock(&b->lock);
}

/* The bus lock is held, or the device is being probed.
 * 버스 잠금을 잡았거나 장치를 probe하는 중이다. */
static int i2c_speed(const struct kw_device *dev, uint32_t hz)
{
    struct kw_i2c_bus *b = dev->data;
    int r = hz < KW_I2C_MIN_HZ ? KW_EINVAL : kw_i2c_ctlr_set_speed(dev, hz);

    if (r == KW_OK) {
        b->hz = hz;
        b->byte_us = (uint16_t)((9000000u - 1u) / hz + 1u);
    }
    return r;
}

int kw_i2c_bus_init(const struct kw_device *dev, uint32_t hz, uint32_t caps, uint32_t max_len, uint32_t max_msgs)
{
    struct kw_i2c_bus *b = dev->data;

    (void)kw_drv_class_part(dev, sizeof *b, &b->lock);      /* kw_i2c_target_init() creates the timer
                                                             * kw_i2c_target_init()이 타이머를 만든다. */
    b->timeout_ms = KW_CFG_I2C_TIMEOUT_MS;
    b->max_len = (uint16_t)max_len;
    b->max_msgs = (uint8_t)max_msgs;
    b->caps = (uint8_t)caps;
#if KW_CFG_I2C_TARGET
    b->tslots = 0;                          /* until kw_i2c_target_init(): the driver before may have had the role
                                             * 이전 드라이버가 이 역할을 맡았을 수 있으므로 kw_i2c_target_init()까지 유지한다. */
#endif
    return i2c_speed(dev, hz);
}

/* ---- transfers --------------------------------------------------------------------------------------------
 * 전송 */
int kw_i2c_transfer(const struct kw_device *bus, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num)
{
    uint32_t i;
    int r;

    if (addr > 0x7Fu || msgs == NULL || num == 0u)
        return KW_EINVAL;
    r = kw_i2c_lock(bus);
    if (r != KW_OK)
        return r;
    const struct kw_i2c_bus *b = bus->data;
    /* The limits belong to the driver that serves the device now, so they are read under the lock.
     * 제한값은 현재 장치를 담당하는 드라이버의 값이므로 잠금을 잡고 읽는다. */
    if (b->max_msgs != 0u && num > b->max_msgs)
        r = KW_ENOTSUP;
    for (i = 0; i < num && r == KW_OK; i++) {
        if (msgs[i].len == 0u)
            r = (b->caps & KW_I2C_CAP_ZERO_LEN) ? KW_OK : KW_ENOTSUP;
        else if (msgs[i].buf == NULL)
            r = KW_EINVAL;
        else if (b->max_len != 0u && msgs[i].len > b->max_len)
            r = KW_ENOTSUP;
    }
#if KW_CFG_I2C_TARGET
    if (r == KW_OK && kw_i2c_target_active(b))
        r = KW_EBUSY;                       /* at once, without the time that a driver gives a busy bus
                                             * 드라이버가 사용 중인 버스를 기다리는 시간 없이 즉시 처리한다. */
#endif
    if (r == KW_OK)
        r = kw_i2c_ctlr_xfer(bus, addr, msgs, num);
    kw_i2c_unlock(bus);
    return r;
}
KW_EXPORT(i2c, kw_i2c_transfer);

int kw_i2c_write_read(const struct kw_device *bus, uint16_t addr, const void *wbuf, uint32_t wlen,
                      void *rbuf, uint32_t rlen)
{
    /* A message has one pointer for both directions; the driver only reads through that of a write.
     * 메시지는 두 방향에 같은 포인터 하나를 쓴다. 쓰기 메시지일 때 드라이버는 포인터가 가리키는 데이터를 읽기만 한다. */
    struct kw_i2c_msg m[2] = {
        { .buf = (uint8_t *)(uintptr_t)wbuf, .len = (uint16_t)wlen, .flags = KW_I2C_M_WRITE },
        { .buf = rbuf, .len = (uint16_t)rlen, .flags = KW_I2C_M_READ },
    };

    if (wlen > 0xFFFFu || rlen > 0xFFFFu)
        return KW_EINVAL;
    return kw_i2c_transfer(bus, addr, m, 2);
}
KW_EXPORT(i2c, kw_i2c_write_read);

static int i2c_one(const struct kw_device *bus, uint16_t addr, uintptr_t buf, uint32_t len, uint8_t flags)
{
    struct kw_i2c_msg m = { .buf = (uint8_t *)buf, .len = (uint16_t)len, .flags = flags };

    return len > 0xFFFFu ? KW_EINVAL : kw_i2c_transfer(bus, addr, &m, 1);
}

int kw_i2c_write(const struct kw_device *bus, uint16_t addr, const void *buf, uint32_t len)
{
    return i2c_one(bus, addr, (uintptr_t)buf, len, KW_I2C_M_WRITE);
}
KW_EXPORT(i2c, kw_i2c_write);

int kw_i2c_read(const struct kw_device *bus, uint16_t addr, void *buf, uint32_t len)
{
    return i2c_one(bus, addr, (uintptr_t)buf, len, KW_I2C_M_READ);
}
KW_EXPORT(i2c, kw_i2c_read);

/* ---- settings and recovery ----------------------------------------------------------------------------------
 * 설정과 복구 */
int kw_i2c_set_speed(const struct kw_device *bus, uint32_t hz)
{
    int r = kw_i2c_lock(bus);

    if (r == KW_OK) {
        r = i2c_speed(bus, hz);
        kw_i2c_unlock(bus);
    }
    return r;
}
KW_EXPORT(i2c, kw_i2c_set_speed);

int kw_i2c_set_timeout(const struct kw_device *bus, uint32_t ms)
{
    int r = ms == 0u || ms > 60000u ? KW_EINVAL : kw_i2c_lock(bus);

    if (r == KW_OK) {
        struct kw_i2c_bus *b = bus->data;
        b->timeout_ms = (uint16_t)ms;
        kw_i2c_unlock(bus);
    }
    return r;
}
KW_EXPORT(i2c, kw_i2c_set_timeout);

int kw_i2c_recover(const struct kw_device *bus)
{
    int r = kw_i2c_lock(bus);

    if (r == KW_OK) {
        r = kw_i2c_ctlr_recover(bus);
        kw_i2c_unlock(bus);
    }
    return r;
}
KW_EXPORT(i2c, kw_i2c_recover);

/* ---- drivers in modules ----------------------------------------------------------------------------------------
 * 모듈의 드라이버 */
#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers what such a driver compiles in: the table and the class part.
 * 별도 함수로 두어 이런 드라이버에 컴파일되는 표와 클래스 부분이 내보내기 키에 포함되게 한다. */
int kw_i2c_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(i2c_drv, "kw/drivers/i2c.h");
KW_EXPORT_RULE(i2c_drv, "const " KW_EXPORT_CODES
               " KW_I2C_M_WRITE KW_I2C_M_READ KW_I2C_CAP_ZERO_LEN KW_I2C_CAP_RECOVER KW_I2C_TEV_START KW_I2C_TEV_RX "
               "KW_I2C_TEV_TX KW_I2C_TEV_END KW_I2C_T_ACK KW_I2C_T_HOLD KW_I2C_T_NACK KW_I2C_TF_READ KW_I2C_TF_RESTART "
               "KW_I2C_TF_GENCALL KW_I2C_END_STOP KW_I2C_END_RESTART KW_I2C_TGT_GENCALL KW_I2C_TGT_WAKE "
               "KW_I2C_TCAP_HOLD KW_I2C_TCAP_ADDR_NACK KW_I2C_TCAP_BYTE_NACK KW_I2C_TCAP_MASK KW_I2C_TCAP_GENCALL "
               "KW_I2C_TCAP_WAKE KW_I2C_TCAP_SENT KW_I2C_MIN_HZ");
#if KW_CFG_I2C_TARGET
KW_EXPORT_RULE(i2c_drv, "const KW_I2C_TX_HOLD KW_I2C_TST_IDLE KW_I2C_TST_OPEN KW_I2C_TST_MUTE KW_I2C_TST_DEAD KW_I2C_TST_HELD");
#endif
KW_EXPORT_ATTR(i2c_drv, kw_i2c_driver_register, kw_i2c_driver_register, "uses=kw_driver,kw_i2c_ops,kw_i2c_bus");
KW_EXPORT(i2c_drv, kw_i2c_bus_init);
KW_EXPORT(i2c_drv, kw_i2c_bus_lock);
KW_EXPORT(i2c_drv, kw_i2c_bus_unlock);
#endif
