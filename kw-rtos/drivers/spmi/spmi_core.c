/* Class core "spmi": the lock of a bus, range checks, the split of a range into commands. */
#include <stddef.h>
#include <kw/drivers/spmi.h>
#include <kw/kw_export.h>

_Static_assert(sizeof(struct kw_spmi_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");
KW_EXPORT_HEADER(spmi, "kw/drivers/spmi.h");
KW_EXPORT_RULE(spmi, "const " KW_EXPORT_CODES
               " KW_SPMI_CMD_EXT_WRITE KW_SPMI_CMD_RESET KW_SPMI_CMD_SLEEP KW_SPMI_CMD_SHUTDOWN KW_SPMI_CMD_WAKEUP "
               "KW_SPMI_CMD_EXT_READ KW_SPMI_CMD_EXT_WRITEL KW_SPMI_CMD_EXT_READL KW_SPMI_CMD_WRITE KW_SPMI_CMD_READ "
               "KW_SPMI_CMD_ZERO_WRITE KW_SPMI_SID_GROUP KW_SPMI_SID_NOACK");

/* ---- the lock of the bus --------------------------------------------------------------------------------- */
void kw_spmi_bus_init(const struct kw_device *dev)
{
    struct kw_spmi_bus *b = dev->data;

    (void)kw_drv_class_part(dev, sizeof *b, &b->lock);
}

int kw_spmi_bus_lock(const struct kw_device *dev)
{
    struct kw_spmi_bus *b = dev->data;

    return kw_drv_mutex_lock(&b->lock);
}

void kw_spmi_bus_unlock(const struct kw_device *dev)
{
    struct kw_spmi_bus *b = dev->data;

    kw_drv_mutex_unlock(&b->lock);
}

/* Takes the lock of a bus that is ready. KW_OK, KW_ENODEV, KW_EISR. */
static int spmi_enter(const struct kw_device *bus)
{
    int r;

    /* Before the lock: a controller that was never probed has no mutex yet, only zeroed memory. After it: suspend() and
     * remove() take it, too, so this answer holds until the unlock. */
    if (!kw_dev_is_ready(bus))
        return KW_ENODEV;
    r = kw_spmi_bus_lock(bus);
    if (r == KW_OK && !kw_dev_is_ready(bus)) {
        kw_spmi_bus_unlock(bus);
        r = KW_ENODEV;
    }
    return r;
}

/* ---- ranges ------------------------------------------------------------------------------------------------ */
static int is_read(uint8_t op) { return (op & 0x20u) != 0u && op != KW_SPMI_CMD_EXT_WRITEL; }

/* What the caller asks for cannot be sent: read: 1 = the slave answers with data. end: first address behind the space. */
static int refused(uint8_t sid, uint32_t addr, const uint8_t *buf, uint32_t len, uint32_t end, int read)
{
    return (sid & 0x30u) != 0u || buf == NULL || len == 0u || addr > end || len > end - addr ||
           (read && (sid & KW_SPMI_SID_GROUP) != 0u);
}

/* One command. The lock is held. A write only reads through buf. */
static int spmi_send(const struct kw_device *bus, uint8_t op, uint8_t sid, uint32_t addr, uint8_t *buf, uint32_t len)
{
    return is_read(op) ? kw_spmi_ctlr_read_cmd(bus, op, sid, (uint16_t)addr, buf, len)
                       : kw_spmi_ctlr_write_cmd(bus, op, sid, (uint16_t)addr, buf, len);
}

/* A checked range, in as many commands as it takes. The lock is held. */
static int spmi_range(const struct kw_device *bus, uint8_t sid, uint32_t addr, uint8_t *buf, uint32_t len, int read)
{
    int r = KW_OK;

    while (len != 0u && r == KW_OK) {
        uint32_t n = addr <= 0xFFu ? 16u : 8u;
        uint8_t op = addr <= 0xFFu ? (read ? KW_SPMI_CMD_EXT_READ : KW_SPMI_CMD_EXT_WRITE)
                                   : (read ? KW_SPMI_CMD_EXT_READL : KW_SPMI_CMD_EXT_WRITEL);

        if (addr <= 0xFFu && n > 0x100u - addr)
            n = 0x100u - addr;
        if (n > len)
            n = len;
        r = spmi_send(bus, op, sid, addr, buf, n);
        addr += n;
        buf += n;
        len -= n;
    }
    return r;
}

static int spmi_rw(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len, int read)
{
    int r = refused(sid, addr, buf, len, 0x10000u, read) ? KW_EINVAL : spmi_enter(bus);

    if (r == KW_OK) {
        r = spmi_range(bus, sid, addr, buf, len, read);
        kw_spmi_bus_unlock(bus);
    }
    return r;
}

int kw_spmi_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len)
{
    return spmi_rw(bus, sid, addr, buf, len, 1);
}
KW_EXPORT(spmi, kw_spmi_read);

int kw_spmi_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len)
{
    return spmi_rw(bus, sid, addr, (uint8_t *)(uintptr_t)buf, len, 0);
}
KW_EXPORT(spmi, kw_spmi_write);

int kw_spmi_update(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t mask, uint8_t value)
{
    uint8_t old, new;
    int r = refused(sid, addr, &value, 1u, 0x10000u, 1) ? KW_EINVAL : spmi_enter(bus);

    if (r != KW_OK)
        return r;
    r = spmi_range(bus, sid, addr, &old, 1u, 1);
    if (r == KW_OK) {
        new = (uint8_t)((old & ~mask) | (value & mask));
        if (new != old)
            r = spmi_range(bus, sid, addr, &new, 1u, 0);
    }
    kw_spmi_bus_unlock(bus);
    return r;
}
KW_EXPORT(spmi, kw_spmi_update);

int kw_spmi_command(const struct kw_device *bus, uint8_t sid, uint8_t opcode)
{
    int r = (sid & 0x30u) != 0u || opcode < KW_SPMI_CMD_RESET || opcode > KW_SPMI_CMD_WAKEUP ? KW_EINVAL : spmi_enter(bus);

    if (r == KW_OK) {
        r = kw_spmi_ctlr_cmd(bus, opcode, sid);
        kw_spmi_bus_unlock(bus);
    }
    return r;
}
KW_EXPORT(spmi, kw_spmi_command);

/* ---- exactly one command ------------------------------------------------------------------------------------- */
/* max: most bytes of the command; end: first address that it does not reach. */
static int spmi_exact(const struct kw_device *bus, uint8_t op, uint8_t sid, uint16_t addr, uintptr_t buf, uint32_t len,
                      uint32_t max, uint32_t end)
{
    uint8_t *p = (uint8_t *)buf;
    int r = len > max || refused(sid, addr, p, len, end, is_read(op)) ? KW_EINVAL : spmi_enter(bus);

    if (r == KW_OK) {
        r = spmi_send(bus, op, sid, addr, p, len);
        kw_spmi_bus_unlock(bus);
    }
    return r;
}

int kw_spmi_reg_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *value)
{
    return spmi_exact(bus, KW_SPMI_CMD_READ, sid, addr, (uintptr_t)value, 1u, 1u, 0x20u);
}
KW_EXPORT(spmi, kw_spmi_reg_read);

int kw_spmi_reg_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t value)
{
    return spmi_exact(bus, KW_SPMI_CMD_WRITE, sid, addr, (uintptr_t)&value, 1u, 1u, 0x20u);
}
KW_EXPORT(spmi, kw_spmi_reg_write);

int kw_spmi_reg0_write(const struct kw_device *bus, uint8_t sid, uint8_t value)
{
    return value > 0x7Fu ? KW_EINVAL : spmi_exact(bus, KW_SPMI_CMD_ZERO_WRITE, sid, 0u, (uintptr_t)&value, 1u, 1u, 1u);
}
KW_EXPORT(spmi, kw_spmi_reg0_write);

int kw_spmi_ext_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *buf, uint32_t len)
{
    return spmi_exact(bus, KW_SPMI_CMD_EXT_READ, sid, addr, (uintptr_t)buf, len, 16u, 0x100u);
}
KW_EXPORT(spmi, kw_spmi_ext_read);

int kw_spmi_ext_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, const uint8_t *buf, uint32_t len)
{
    return spmi_exact(bus, KW_SPMI_CMD_EXT_WRITE, sid, addr, (uintptr_t)buf, len, 16u, 0x100u);
}
KW_EXPORT(spmi, kw_spmi_ext_write);

int kw_spmi_extl_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len)
{
    return spmi_exact(bus, KW_SPMI_CMD_EXT_READL, sid, addr, (uintptr_t)buf, len, 8u, 0x10000u);
}
KW_EXPORT(spmi, kw_spmi_extl_read);

int kw_spmi_extl_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len)
{
    return spmi_exact(bus, KW_SPMI_CMD_EXT_WRITEL, sid, addr, (uintptr_t)buf, len, 8u, 0x10000u);
}
KW_EXPORT(spmi, kw_spmi_extl_write);

/* ---- drivers in modules ----------------------------------------------------------------------------------------- */
#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers what such a driver compiles in: the table and the class part. */
int kw_spmi_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(spmi_drv, "kw/drivers/spmi.h");
KW_EXPORT_RULE(spmi_drv, "const " KW_EXPORT_CODES
               " KW_SPMI_CMD_EXT_WRITE KW_SPMI_CMD_RESET KW_SPMI_CMD_SLEEP KW_SPMI_CMD_SHUTDOWN KW_SPMI_CMD_WAKEUP "
               "KW_SPMI_CMD_EXT_READ KW_SPMI_CMD_EXT_WRITEL KW_SPMI_CMD_EXT_READL KW_SPMI_CMD_WRITE KW_SPMI_CMD_READ "
               "KW_SPMI_CMD_ZERO_WRITE KW_SPMI_SID_GROUP KW_SPMI_SID_NOACK");
KW_EXPORT_ATTR(spmi_drv, kw_spmi_driver_register, kw_spmi_driver_register, "uses=kw_driver,kw_spmi_ops,kw_spmi_bus");
KW_EXPORT(spmi_drv, kw_spmi_bus_init);
KW_EXPORT(spmi_drv, kw_spmi_bus_lock);
KW_EXPORT(spmi_drv, kw_spmi_bus_unlock);
#endif
