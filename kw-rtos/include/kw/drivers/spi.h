/* Class "spi" (KW_CLASS_SPI): controllers of a serial bus with a clock, two data lines and a chip select per device; for
 * memory chips also two or four data lines.
 *
 * Consumers call kw_spi_transfer() and its companions, or kw_spi_mem() for the commands of a memory chip. The class core
 * (drivers/spi/spi_core.c) takes the lock of the bus and tests the state of the controller. A controller driver fills in
 * struct kw_spi_ops and has struct kw_spi_bus as the first member of its data.
 *
 * Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the scheduler
 * starts. */
#ifndef KW_DRIVERS_SPI_H
#define KW_DRIVERS_SPI_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>

/* How to talk to one device of the bus: 8 bytes. A controller compares the CONTENTS with what it last programmed, so the
 * object may live anywhere, also on the stack, and may change between two transfers. */
struct kw_spi_config {
    uint32_t hz;                    /* highest clock rate the device takes, not 0; the controller uses the highest it can
                                     * make that is not above it */
    uint8_t  mode;                  /* KW_SPI_CPHA | KW_SPI_CPOL | KW_SPI_CS_HIGH | KW_SPI_LSB_FIRST */
    uint8_t  bits;                  /* bits in a word: 8; 16 and 32 if the controller can */
    uint8_t  cs;                    /* chip select line of the controller, from 0 */
    uint8_t  reserved;              /* 0 */
};
/* Bits of kw_spi_config.mode. */
#define KW_SPI_CPHA      0x01u      /* sample on the second clock edge */
#define KW_SPI_CPOL      0x02u      /* the clock idles high */
#define KW_SPI_MODE_0    0x00u      /* CPOL 0, CPHA 0 */
#define KW_SPI_MODE_3    0x03u      /* CPOL 1, CPHA 1 */
#define KW_SPI_CS_HIGH   0x04u      /* the chip select is active high */
#define KW_SPI_LSB_FIRST 0x08u      /* the lowest bit of a word goes first */

/* One buffer of a transfer: 12 bytes. `len` bytes are clocked out and in at the same time. */
struct kw_spi_buf {
    const void *tx;                 /* NULL: send 0xFF */
    void       *rx;                 /* NULL: discard what comes in */
    uint32_t    len;                /* bytes, not 0; a multiple of the word size; words in the byte order of the CPU */
};

/* One command of a memory chip in one chip-select cycle: 16 bytes, on the stack of the caller. */
struct kw_spi_mem_op {
    uint8_t  opcode;                /* always on one line */
    uint8_t  addr_len;              /* address bytes: 0, 3 or 4 */
    uint8_t  dummy;                 /* clocks between address and data, mode clocks included. The lines of the address
                                     * phase are driven high for at least the first two (a mode byte reads FFh), then high
                                     * or released */
    uint8_t  flags;                 /* KW_SPI_MEM_*; bits 6 and 7 belong to the caller: a controller ignores them */
    uint32_t addr;                  /* most significant byte first on the bus */
    void    *data;                  /* where the data go; with KW_SPI_MEM_OUT where they come from, and nothing is written
                                     * there: a constant buffer needs a cast */
    uint32_t len;                   /* data bytes; 0: no data phase */
};
/* Bits of kw_spi_mem_op.flags. */
#define KW_SPI_MEM_ADDR_2 0x01u     /* address and dummy phase on 2 lines; */
#define KW_SPI_MEM_ADDR_4 0x02u     /* ... on 4; neither: on 1 */
#define KW_SPI_MEM_DATA_2 0x04u     /* data phase on 2 lines; */
#define KW_SPI_MEM_DATA_4 0x08u     /* ... on 4; neither: on 1 */
#define KW_SPI_MEM_LINES  0x0Fu     /* all four: 0 means one line everywhere */
#define KW_SPI_MEM_OUT    0x10u     /* the data go to the device; else they are read from it */
#define KW_SPI_MEM_CHECK  0x20u     /* touch nothing: KW_OK if this controller can run exactly this command with this
                                     * configuration, else KW_ENOTSUP. `data` may be NULL */

/* Operations of a controller driver. The mandatory one comes first: "mandatory-ops": 1 in classes.json. New operations are
 * appended; none is ever removed, moved or made to depend on an option. The core calls both with the lock of the bus held,
 * thread or boot. */
struct kw_spi_ops {
    /* Mandatory. Programs the controller for cfg if it differs from what is programmed (with the chip select released),
     * asserts the chip select of cfg, exchanges bufs[0 .. n - 1] back to back and releases the chip select, also after an
     * error. KW_OK; KW_ENOTSUP: word size, mode or chip select that the controller lacks; KW_EINVAL: hz is 0 or below what
     * it can make; KW_ETIMEOUT: the controller did not finish a word. */
    int (*transfer)(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n);
    /* Optional (NULL). One chip-select cycle for op; configuration, time-outs and results as transfer. A driver that has it
     * runs every command on one line with 0, 3 or 4 address bytes and 0 or 8 dummy clocks. A controller that runs nothing
     * but memory commands answers KW_ENOTSUP in transfer. */
    int (*mem)(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
};

/* Class part of a bus: the FIRST member of struct <driver>_data of every controller driver. */
struct kw_spi_bus {
    kw_drv_mutex_t lock;            /* one transfer, or one locked sequence, at a time; recursive */
    struct kw_spi_config cur;       /* CONTENTS of the configuration that the hardware is programmed for; hz 0: none */
};

/* For the operations of a controller driver: returns 1 if cfg differs in any member from the configuration that was applied
 * last, and remembers it then, else 0. cfg->hz is not 0. The lock of the bus is held. */
static inline int kw_spi_cfg_is_new(struct kw_spi_bus *b, const struct kw_spi_config *cfg)
{
    if (b->cur.hz == cfg->hz && b->cur.mode == cfg->mode && b->cur.bits == cfg->bits && b->cur.cs == cfg->cs)
        return 0;
    b->cur = *cfg;
    return 1;
}
/* The hardware has lost its settings (start, resume) or refused the last configuration: the next transfer programs it
 * again. The lock of the bus is held, or nobody uses the bus yet. */
static inline void kw_spi_cfg_forget(struct kw_spi_bus *b) { b->cur.hz = 0u; }

#ifndef KW_MODULE_BUILD
/* For the class core: one jump to the operation of the controller. The lock of the bus is held, the arguments are checked. */
static inline __attribute__((always_inline))
int kw_spi_ctlr_transfer(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    return KW_API(dev, struct kw_spi_ops)->transfer(dev, cfg, bufs, n);
}
#endif

/* ---- what a controller driver calls --------------------------------------------------------------- */
/* Initialises the class part of the bus: the lock, and no configuration is in force. For probe(). Thread or boot. */
void kw_spi_bus_init(const struct kw_device *dev);
/* Waits for the running transfer or locked sequence and keeps others out until kw_spi_bus_unlock(). For suspend() and
 * remove(): it does not ask for the state of the device. KW_OK; KW_EISR: not locked. The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_spi_bus_lock(const struct kw_device *dev);
/* Releases what kw_spi_bus_lock() took. Thread. */
void kw_spi_bus_unlock(const struct kw_device *dev);
#if KW_CFG_DRIVER_MODULES
/* What a loadable controller driver calls instead of kw_driver_register(): same arguments, results and context. */
int kw_spi_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* ---- for the users of a bus ----------------------------------------------------------------------- */
/* One chip-select cycle with `n` buffers. Takes the lock of the bus. KW_OK; KW_EINVAL: cfg or bufs NULL, cfg->hz 0, n 0, a
 * buffer of length 0; KW_ENODEV: the controller is not ready; KW_EISR: called where nothing may block; the results of the
 * controller (struct kw_spi_ops). Thread or boot. */
int kw_spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n);
/* Keeps the bus for a sequence of transfers that nobody else may interleave; the chip select is released between them. The
 * lock is recursive. KW_OK; KW_ENODEV or KW_EISR: not locked. The result must be used. Thread or boot. */
__attribute__((warn_unused_result)) int kw_spi_lock(const struct kw_device *bus);
/* Releases what kw_spi_lock() took: once per successful lock. Thread or boot. */
void kw_spi_unlock(const struct kw_device *bus);
/* kw_spi_transfer() for the holder of kw_spi_lock(bus), without a round trip of the lock. Results as there, but never
 * KW_ENODEV: the bus was ready when it was locked, and suspend and remove wait for the lock. KW_EPERM: the caller does not
 * hold the bus. Thread or boot. */
int kw_spi_transfer_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n);
/* One command of a memory chip. Takes the lock of the bus. KW_OK; KW_ENOTSUP: number of lines, dummy clocks or address
 * bytes that the controller cannot make; KW_EINVAL: cfg or op NULL, cfg->hz 0, more than 4 address bytes, an address that does
 * not fit into 3 when there are 3, data NULL with len != 0 and without KW_SPI_MEM_CHECK; KW_ENODEV; KW_EISR; the results of
 * the controller. Thread or boot.
 * The bus does not know what is behind a chip select. This call and kw_spi_transfer() reach a flash chip past every check of its
 * driver, its closed areas included (kw/guard.h): use them for devices that have no driver, not on the chip select of a flash. */
int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
/* kw_spi_mem() for the holder of kw_spi_lock(bus): as kw_spi_transfer_held(). KW_EPERM: the caller does not hold the bus.
 * Thread or boot. */
int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

/* Sends tx_len bytes (at least 1), then receives rx_len bytes (may be 0), in one chip-select cycle. Results and contexts
 * as kw_spi_transfer(). */
static inline int kw_spi_write_then_read(const struct kw_device *bus, const struct kw_spi_config *cfg,
                                         const void *tx, uint32_t tx_len, void *rx, uint32_t rx_len)
{
    const struct kw_spi_buf bufs[2] = { { tx, NULL, tx_len }, { NULL, rx, rx_len } };

    return kw_spi_transfer(bus, cfg, bufs, rx_len != 0u ? 2u : 1u);
}

#endif /* KW_DRIVERS_SPI_H */
