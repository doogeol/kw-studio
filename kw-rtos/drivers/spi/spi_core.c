/* Class core "spi": the lock of a bus, the checks in front of the controller, and memory commands on a controller that
 * knows only plain transfers. */
#include <string.h>
#include <kw/drivers/spi.h>
#include <kw/kw_export.h>

_Static_assert(sizeof(struct kw_spi_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

KW_EXPORT_HEADER(spi, "kw/drivers/spi.h");
KW_EXPORT_RULE(spi, "const " KW_EXPORT_CODES
               " KW_SPI_CPHA KW_SPI_CPOL KW_SPI_MODE_0 KW_SPI_MODE_3 KW_SPI_CS_HIGH KW_SPI_LSB_FIRST KW_SPI_MEM_ADDR_2 "
               "KW_SPI_MEM_ADDR_4 KW_SPI_MEM_DATA_2 KW_SPI_MEM_DATA_4 KW_SPI_MEM_LINES KW_SPI_MEM_OUT KW_SPI_MEM_CHECK");

/* ---- the lock ------------------------------------------------------------------------------------- */
void kw_spi_bus_init(const struct kw_device *dev)
{
    struct kw_spi_bus *b = dev->data;

    (void)kw_drv_class_part(dev, sizeof *b, &b->lock);      /* the lock is the only kernel object in it */
    kw_spi_cfg_forget(b);
}

int kw_spi_bus_lock(const struct kw_device *dev) { return kw_drv_mutex_lock(&((struct kw_spi_bus *)dev->data)->lock); }
void kw_spi_bus_unlock(const struct kw_device *dev) { kw_drv_mutex_unlock(&((struct kw_spi_bus *)dev->data)->lock); }

/* The state is asked twice. Before the lock: the data of a controller whose probe never ran are zero, and no thread may
 * wait for a mutex that was never initialised. Under the lock: the driver core changes the state before it calls suspend
 * and remove, which take the lock, too, so what is seen here holds until the unlock. */
int kw_spi_lock(const struct kw_device *bus)
{
    struct kw_spi_bus *b = bus->data;
    int r;

    if (!kw_dev_is_ready(bus))
        return KW_ENODEV;
    r = kw_drv_mutex_lock(&b->lock);
    if (r != KW_OK)
        return r;
    if (!kw_dev_is_ready(bus)) {
        kw_drv_mutex_unlock(&b->lock);
        return KW_ENODEV;
    }
    return KW_OK;
}
KW_EXPORT(spi, kw_spi_lock);

void kw_spi_unlock(const struct kw_device *bus)
{
    kw_drv_mutex_unlock(&((struct kw_spi_bus *)bus->data)->lock);
}
KW_EXPORT(spi, kw_spi_unlock);

/* 1 if the caller holds the bus. Only the answer "it is mine" matters, and that one only the caller itself can change.
 * Before the scheduler starts there is no thread, and the owner of a taken mutex is NULL, too. */
static int spi_is_mine(const struct kw_device *bus)
{
    const struct kw_spi_bus *b = bus->data;

    return b->lock.nest != 0u && b->lock.owner == kw_thread_self();
}

/* ---- transfers ------------------------------------------------------------------------------------ */
/* The arguments come before the state: a wrong call is refused without touching anything. */
static int spi_is_bad(const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    if (cfg == NULL || cfg->hz == 0u || bufs == NULL || n == 0u)
        return 1;
    while (n-- != 0u)
        if (bufs[n].len == 0u)
            return 1;
    return 0;
}

int kw_spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    int r = spi_is_bad(cfg, bufs, n) ? KW_EINVAL : kw_spi_lock(bus);

    if (r == KW_OK) {
        r = kw_spi_ctlr_transfer(bus, cfg, bufs, n);
        kw_spi_unlock(bus);
    }
    return r;
}
KW_EXPORT(spi, kw_spi_transfer);

int kw_spi_transfer_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    if (spi_is_bad(cfg, bufs, n))
        return KW_EINVAL;
    return spi_is_mine(bus) ? kw_spi_ctlr_transfer(bus, cfg, bufs, n) : KW_EPERM;
}
KW_EXPORT(spi, kw_spi_transfer_held);

/* ---- memory commands ------------------------------------------------------------------------------ */
static int spi_mem_is_bad(const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    return cfg == NULL || cfg->hz == 0u || op == NULL || op->addr_len > 4u ||
           (op->addr_len == 3u && op->addr > 0xFFFFFFu) ||      /* the byte that is not sent makes it another address */
           (op->len != 0u && op->data == NULL && (op->flags & KW_SPI_MEM_CHECK) == 0u);
}

/* A memory command as a transfer: opcode, address and one FFh per 8 dummy clocks go into a header on the stack. */
static int spi_mem_as_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    struct kw_spi_buf bufs[2] = { { NULL, NULL, 0u }, { NULL, NULL, 0u } };
    uint32_t i, n = 1u + op->addr_len + op->dummy / 8u;
    uint8_t hdr[8];

    if ((op->flags & KW_SPI_MEM_LINES) != 0u || (op->dummy & 7u) != 0u || n > sizeof hdr)
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    memset(hdr, 0xFF, sizeof hdr);
    hdr[0] = op->opcode;
    for (i = 0u; i < op->addr_len; i++)
        hdr[op->addr_len - i] = (uint8_t)(op->addr >> (8u * i));
    bufs[0].tx = hdr;
    bufs[0].len = n;
    if ((op->flags & KW_SPI_MEM_OUT) != 0u)
        bufs[1].tx = op->data;
    else
        bufs[1].rx = op->data;
    bufs[1].len = op->len;
    return kw_spi_ctlr_transfer(bus, cfg, bufs, op->len != 0u ? 2u : 1u);
}

/* The lock is held, the arguments are checked. */
static int spi_mem_run(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct kw_spi_ops *ops = KW_API(bus, struct kw_spi_ops);

    return ops->mem != NULL ? ops->mem(bus, cfg, op) : spi_mem_as_transfer(bus, cfg, op);
}

int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    int r = spi_mem_is_bad(cfg, op) ? KW_EINVAL : kw_spi_lock(bus);

    if (r == KW_OK) {
        r = spi_mem_run(bus, cfg, op);
        kw_spi_unlock(bus);
    }
    return r;
}
KW_EXPORT(spi, kw_spi_mem);

int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    if (spi_mem_is_bad(cfg, op))
        return KW_EINVAL;
    return spi_is_mine(bus) ? spi_mem_run(bus, cfg, op) : KW_EPERM;
}
KW_EXPORT(spi, kw_spi_mem_held);

/* ---- for loadable controller drivers -------------------------------------------------------------- */
#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers the table and the class part of the bus. */
int kw_spi_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(spi_drv, "kw/drivers/spi.h");
KW_EXPORT_RULE(spi_drv, "const " KW_EXPORT_CODES
               " KW_SPI_CPHA KW_SPI_CPOL KW_SPI_MODE_0 KW_SPI_MODE_3 KW_SPI_CS_HIGH KW_SPI_LSB_FIRST KW_SPI_MEM_ADDR_2 "
               "KW_SPI_MEM_ADDR_4 KW_SPI_MEM_DATA_2 KW_SPI_MEM_DATA_4 KW_SPI_MEM_LINES KW_SPI_MEM_OUT KW_SPI_MEM_CHECK");
KW_EXPORT_ATTR(spi_drv, kw_spi_driver_register, kw_spi_driver_register, "uses=kw_driver,kw_spi_ops,kw_spi_bus");
KW_EXPORT(spi_drv, kw_spi_bus_init);
KW_EXPORT(spi_drv, kw_spi_bus_lock);
KW_EXPORT(spi_drv, kw_spi_bus_unlock);
#endif
