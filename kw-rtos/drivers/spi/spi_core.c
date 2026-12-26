/* Class core "spi": the lock of a bus, the checks in front of the controller, memory commands on a controller that knows only
 * plain transfers, and who may use the chip select of a flash. */
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drivers/spi.h>
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include <kw/kw_export.h>
#include "spi/spi_owner.h"

_Static_assert(sizeof(struct kw_spi_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

KW_EXPORT_HEADER(spi, "kw/drivers/spi.h");
KW_EXPORT_RULE(spi, "const " KW_EXPORT_CODES
               " KW_SPI_CPHA KW_SPI_CPOL KW_SPI_MODE_0 KW_SPI_MODE_3 KW_SPI_CS_HIGH KW_SPI_LSB_FIRST KW_SPI_MEM_ADDR_2 "
               "KW_SPI_MEM_ADDR_4 KW_SPI_MEM_DATA_2 KW_SPI_MEM_DATA_4 KW_SPI_MEM_LINES KW_SPI_MEM_OUT KW_SPI_MEM_CHECK");

/* ---- the lock ------------------------------------------------------------------------------------- */
#if KW_DT_SPI_FLASH_CS > 0
/* The state has one writer, the driver core, and only a device of the image has a mask here: that of a copy may say anything. The
 * core also calls remove() behind a probe() whose interrupt line was refused, in the state of a start. */
int kw_spi_life(const struct kw_device *bus, uint32_t what)
{
    if (KW_GUARD_CHECK(SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u && (kw_dev_state(bus) == KW_DEV_STARTING ||
                                                                   (what == KW_SPI_LIFE_STOP && kw_dev_state(bus) == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, what);
}
#endif

void kw_spi_bus_init(const struct kw_device *dev)
{
    struct kw_spi_bus *b = dev->data;

#if KW_DT_SPI_FLASH_CS > 0
    if (kw_dt_spi_flash_cs(dev) != 0u && kw_spi_life(dev, KW_SPI_LIFE_START) != KW_OK)
        return;
#endif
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

/* 1 if the caller, thread `me`, holds the bus. Only the answer "it is mine" matters, and that one only the caller itself can
 * change. Before the scheduler starts there is no thread, and the owner of a taken mutex is NULL, too. */
static inline __attribute__((always_inline)) int spi_is_mine(const struct kw_device *bus, const kw_thread_t *me)
{
    const struct kw_spi_bus *b = bus->data;

    return b->lock.nest != 0u && b->lock.owner == me;
}

#if KW_DT_DMA_GRANTS > 0
/* For the door of class dma (dma/dma_owner.h). */
int kw_spi_is_mine(const struct kw_device *bus) { return spi_is_mine(bus, kw_thread_self()) && !kw_is_in_isr(); }
#endif

/* ---- the chip select of a flash ------------------------------------------------------------------- */
/* The entry check: KW_EPERM for a line that belongs to a flash. A number above 7, which no controller has, counts as its low bits:
 * if they name a closed line, the call is refused here and not by the controller. */
static int spi_entry(const struct kw_device *bus, const struct kw_spi_config *cfg)
{
#if KW_DT_SPI_FLASH_CS > 0
    if (!KW_GUARD_CHECK(SPI_ENTRY, (kw_dt_spi_flash_cs(bus) >> (cfg->cs & 7u) & 1u) == 0u))
        return KW_EPERM;
#else
    (void)bus; (void)cfg;
#endif
    return KW_OK;
}

#if KW_DT_SPI_FLASH_CS > 0
#if KW_CFG_SIM_BUS
struct kw_spi_flash_cs kw_spi_test_flash;       /* spi_owner.h */
#define SPI_ROWS    (KW_DT_SPI_FLASH_CS + 1u)
#define SPI_ROW(i)  ((i) < KW_DT_SPI_FLASH_CS ? &kw_spi_flash_cs[i] : &kw_spi_test_flash)
#else
#define SPI_ROWS    KW_DT_SPI_FLASH_CS
#define SPI_ROW(i)  (&kw_spi_flash_cs[i])
#endif

/* For the drivers of flash chips: no export line, see spi_owner.h. As kw_spi_life(), for a device that has a row. */
int kw_spi_flash_life(const struct kw_device *flash, uint32_t what)
{
    uint32_t i, state = kw_dev_state(flash);
    int mine = 0;

    for (i = 0u; i < SPI_ROWS; i++)
        mine |= SPI_ROW(i)->owner == flash;
    if (KW_GUARD_CHECK(SPI_LIFE, mine && (state == KW_DEV_STARTING || (what == KW_SPI_LIFE_STOP && state == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)flash, what);
}

/* One pass for each row of kw_spi_flash_cs[], open for the time of one command. Open is one single value, which names the thread
 * and the row; every other one is closed, 0 and whatever a wild write leaves included. Written under the lock of the bus, by the
 * thread that it names; somebody who has jumped past the lock may read it meanwhile, a whole word like every other reader. */
static uint32_t spi_pass[SPI_ROWS];

/* Bit 0 is set, because the address of a thread is even: never 0, also before the scheduler starts, where there is no thread. */
static inline uint32_t spi_pass_open(uint32_t row, const kw_thread_t *me)
{
    return (uint32_t)(uintptr_t)me ^ (0x4B570001u ^ row << 8);
}

/* A caller of the controller without the lock of a bus that has a flash. Nothing may be touched here, not even what the controller
 * remembers: the bus belongs to another thread. A free line is a mistake of the caller; the line of a flash is a trip, as in
 * kw_spi_pass(). */
int kw_spi_not_held(const struct kw_device *bus, uint32_t flash_cs, uint32_t cs)
{
    if (KW_GUARD_CHECK(SPI_HELD, 0))
        return KW_OK;
    if ((flash_cs >> (cs & 7u) & 1u) == 0u)
        return KW_EPERM;
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, cs);
}

/* The issue check, for a line that is closed. It does not rely on anything that the entry has looked at. An interrupt handler has
 * no pass, also when it has interrupted the thread that has one. */
int kw_spi_pass(const struct kw_device *bus, uint32_t cs)
{
    const kw_thread_t *me = kw_thread_self();
    uint32_t i;
    int open = 0;

    kw_barrier();
    for (i = 0u; i < SPI_ROWS; i++)
        if (SPI_ROW(i)->bus == bus && SPI_ROW(i)->cs == cs)
            open |= spi_pass[i] == spi_pass_open(i, me) && !kw_is_in_isr();
    if (KW_GUARD_CHECK(SPI_ISSUE, open))
        return KW_OK;
    kw_spi_cfg_forget(bus->data);
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, cs);
}
#endif

/* ---- transfers ------------------------------------------------------------------------------------ */
/* One jump to the operation of the controller. The lock of the bus is held, the arguments are checked. */
static inline __attribute__((always_inline))
int spi_ctlr_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    return KW_API(bus, struct kw_spi_ops)->transfer(bus, cfg, bufs, n);
}

/* The arguments come before the state: a wrong call is refused without touching anything. */
static int spi_check(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    if (cfg == NULL || cfg->hz == 0u || bufs == NULL || n == 0u)
        return KW_EINVAL;
    while (n-- != 0u)
        if (bufs[n].len == 0u)
            return KW_EINVAL;
    return spi_entry(bus, cfg);
}

int kw_spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    int r = spi_check(bus, cfg, bufs, n);

    if (r == KW_OK)
        r = kw_spi_lock(bus);
    if (r == KW_OK) {
        r = spi_ctlr_transfer(bus, cfg, bufs, n);
        kw_spi_unlock(bus);
    }
    return r;
}
KW_EXPORT(spi, kw_spi_transfer);

int kw_spi_transfer_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    int r = spi_check(bus, cfg, bufs, n);

    if (r != KW_OK)
        return r;
    return spi_is_mine(bus, kw_thread_self()) ? spi_ctlr_transfer(bus, cfg, bufs, n) : KW_EPERM;
}
KW_EXPORT(spi, kw_spi_transfer_held);

/* ---- memory commands ------------------------------------------------------------------------------ */
/* The arguments alone. The driver of a flash comes in by kw_spi_mem_owner(), which has a check of its own for the line. */
static int spi_mem_is_bad(const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    return cfg == NULL || cfg->hz == 0u || op == NULL || op->addr_len > 4u ||
           (op->addr_len == 3u && op->addr > 0xFFFFFFu) ||      /* the byte that is not sent makes it another address */
           (op->len != 0u && op->data == NULL && (op->flags & KW_SPI_MEM_CHECK) == 0u);
}

static int spi_mem_check(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    return spi_mem_is_bad(cfg, op) ? KW_EINVAL : spi_entry(bus, cfg);
}

/* A memory command as a transfer: opcode, address and one FFh per 8 dummy clocks go into a header on the stack. Not inline: the
 * others would need that stack, too. */
static __attribute__((noinline)) int spi_mem_as_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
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
    return spi_ctlr_transfer(bus, cfg, bufs, op->len != 0u ? 2u : 1u);
}

/* The lock is held, the arguments are checked. */
static int spi_mem_run(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct kw_spi_ops *ops = KW_API(bus, struct kw_spi_ops);

    return ops->mem != NULL ? ops->mem(bus, cfg, op) : spi_mem_as_transfer(bus, cfg, op);
}

int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    int r = spi_mem_check(bus, cfg, op);

    if (r == KW_OK)
        r = kw_spi_lock(bus);
    if (r == KW_OK) {
        r = spi_mem_run(bus, cfg, op);
        kw_spi_unlock(bus);
    }
    return r;
}
KW_EXPORT(spi, kw_spi_mem);

int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    int r = spi_mem_check(bus, cfg, op);

    if (r != KW_OK)
        return r;
    return spi_is_mine(bus, kw_thread_self()) ? spi_mem_run(bus, cfg, op) : KW_EPERM;
}
KW_EXPORT(spi, kw_spi_mem_held);

#if KW_DT_SPI_FLASH_CS > 0
/* For the drivers of flash chips: no export line, see spi_owner.h. */
int kw_spi_mem_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct kw_spi_flash_cs *row = NULL;
    const kw_thread_t *me = kw_thread_self();
    uint32_t i, at = 0u;
    int r;

    for (i = 0u; i < SPI_ROWS; i++)
        if (owner != NULL && SPI_ROW(i)->owner == owner) {      /* NULL: the row of a disabled node, which nobody has */
            row = SPI_ROW(i);
            at = i;
        }
    if (row == NULL)
        return KW_EPERM;
    if (spi_mem_is_bad(cfg, op))
        return KW_EINVAL;
    if (!spi_is_mine(row->bus, me))
        return KW_EPERM;
    if (!KW_GUARD_CHECK(SPI_OWNER, cfg->cs == row->cs))
        return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)row->bus, cfg->cs);
    spi_pass[at] = spi_pass_open(at, me);
    kw_barrier();
    r = spi_mem_run(row->bus, cfg, op);
    kw_barrier();
    spi_pass[at] = 0u;
    return r;
}
#endif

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
