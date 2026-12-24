/* Class core "i2c": the lock of a bus and the checks of a transfer. The target role is in i2c_target.c. */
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

/* ---- the lock of the bus ------------------------------------------------------------------------------ */
int kw_i2c_lock(const struct kw_device *bus)
{
    struct kw_i2c_bus *b = bus->data;
    int r;

    /* Before the lock: a controller that was never probed has no mutex yet, only zeroed memory. After it: suspend() and
     * remove() take it, too, so this answer holds until the unlock. */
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
    struct kw_i2c_bus *b = bus->data;

    kw_drv_mutex_unlock(&b->lock);
}
KW_EXPORT(i2c, kw_i2c_unlock);

/* ---- for controller drivers ----------------------------------------------------------------------------- */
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

/* The bus lock is held, or the device is being probed. */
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

    (void)kw_drv_class_part(dev, sizeof *b, &b->lock);      /* kw_i2c_target_init() creates the timer */
    b->timeout_ms = KW_CFG_I2C_TIMEOUT_MS;
    b->max_len = (uint16_t)max_len;
    b->max_msgs = (uint8_t)max_msgs;
    b->caps = (uint8_t)caps;
#if KW_CFG_I2C_TARGET
    b->tslots = 0;                          /* until kw_i2c_target_init(): the driver before may have had the role */
#endif
    return i2c_speed(dev, hz);
}

/* ---- transfers -------------------------------------------------------------------------------------------- */
int kw_i2c_transfer(const struct kw_device *bus, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num)
{
    const struct kw_i2c_bus *b = bus->data;
    uint32_t i;
    int r;

    if (addr > 0x7Fu || msgs == NULL || num == 0u)
        return KW_EINVAL;
    r = kw_i2c_lock(bus);
    if (r != KW_OK)
        return r;
    /* The limits belong to the driver that serves the device now, so they are read under the lock. */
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
        r = KW_EBUSY;                       /* at once, without the time that a driver gives a busy bus */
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
    /* A message has one pointer for both directions; the driver only reads through that of a write. */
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

/* ---- settings and recovery ---------------------------------------------------------------------------------- */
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
    struct kw_i2c_bus *b = bus->data;
    int r = ms == 0u || ms > 60000u ? KW_EINVAL : kw_i2c_lock(bus);

    if (r == KW_OK) {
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

/* ---- drivers in modules ---------------------------------------------------------------------------------------- */
#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers what such a driver compiles in: the table and the class part. */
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
