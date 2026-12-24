/* kw-rtos driver model: driver objects, device objects and the calls of the driver core.
 *
 * With KW_CFG_DRIVER_MODEL = 0 (a firmware without drivers) only the references, struct kw_ofile and the ioctl numbers
 * are left, and struct kw_device is an incomplete type.
 *
 * Contexts in the comments: "boot" is the time before the calling core schedules, "thread" a thread with interrupts
 * enabled, "interrupt" an interrupt handler, "any" all of them, also with interrupts masked. Sizes are those of a
 * 32-bit target. doc/drivers.md is the guide for driver authors. */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H

#include <stddef.h>
#include <stdint.h>
#include "kw/kw_config.h"
#include "kw/kw_err.h"

struct kw_device;
struct kw_ofile;

/* ---- references written by the devicetree generator ----------------------------------------------- */
/* One clock input of a device: 8 bytes. The calls that take it belong to class "clock". */
struct kw_clk_ref {
    const struct kw_device *dev;    /* clock controller. NULL: a fixed clock that always runs */
    uint32_t id;                    /* dev != NULL: number at the controller. dev == NULL: rate in Hz, 0 = no clock */
};

/* Member "res" of the configuration of a memory-mapped device: 12 bytes. */
struct kw_res {
    uintptr_t base;                 /* register base for kw/reg.h: a bus address, never a host pointer */
    struct kw_clk_ref clk;          /* clock of the register interface */
};

/* ---- one open file: 16 bytes ---------------------------------------------------------------------- */
/* Storage of the caller of kw_dev_open(), which fills it in. */
struct kw_ofile {
    const struct kw_device *dev;    /* NULL: not open */
    uint32_t pos;                   /* seekable devices: byte position, advanced by read and write, set by lseek */
    void    *priv;                  /* owned by the driver or its class core, set in open() */
    uint16_t flags;                 /* open flags as passed to kw_dev_open() */
    uint8_t  owner;                 /* POSIX layer: module that owns the descriptor, 0 = firmware */
    uint8_t  refs;                  /* POSIX layer: users of this entry */
};

/* ---- ioctl command numbers (Linux layout) --------------------------------------------------------- */
/* Bits 31:30 direction, 29:16 size of *arg in bytes, 15:8 group, 7:0 number. *arg has members of fixed width, no
 * pointers and no padding. A driver answers a command that it does not know with KW_ENOTSUP. */
#define KW_IOC_NONE  0u             /* direction: *arg is not used */
#define KW_IOC_WRITE 1u             /* the caller's data go to the driver */
#define KW_IOC_READ  2u             /* the driver's data go to the caller */
/* Command number from its four parts; `size` is below 16384. A constant expression, as all macros here. */
#define KW_IOC(dir, group, nr, size) \
    (((uint32_t)(dir) << 30) | ((uint32_t)(size) << 16) | ((uint32_t)(group) << 8) | (uint32_t)(nr))
/* Command without an argument. */
#define KW_IO(group, nr)        KW_IOC(KW_IOC_NONE, group, nr, 0u)
/* Command whose argument, of type `t`, is filled in by the driver. */
#define KW_IOR(group, nr, t)    KW_IOC(KW_IOC_READ, group, nr, sizeof(t))
/* Command whose argument, of type `t`, is read by the driver. */
#define KW_IOW(group, nr, t)    KW_IOC(KW_IOC_WRITE, group, nr, sizeof(t))
/* Command whose argument, of type `t`, is read and changed by the driver. */
#define KW_IOWR(group, nr, t)   KW_IOC(KW_IOC_READ | KW_IOC_WRITE, group, nr, sizeof(t))
/* The parts of a command number: direction, bytes of *arg, group, number. */
#define KW_IOC_DIR(cmd)         ((uint32_t)(cmd) >> 30)
#define KW_IOC_SIZE(cmd)        (((uint32_t)(cmd) >> 16) & 0x3FFFu)
#define KW_IOC_GROUP(cmd)       (((uint32_t)(cmd) >> 8) & 0xFFu)
#define KW_IOC_NR(cmd)          ((uint32_t)(cmd) & 0xFFu)

/* Groups: 'K' every class (below); owned by the class headers: 'U' serial, 'I' i2c, 'S' spi, 'P' spmi,
 * 'F' flash, 'M' mmc, 'B' block, 'W' watchdog, 'T' timer, 'C' clock, 'D' dma. 0x80..0xFF: one driver. */

/* Argument of KW_IOC_GEOMETRY: 8 bytes. */
struct kw_ioc_geometry {
    uint32_t unit;                  /* bytes per addressable unit: 1 (flash), 512 (eMMC) */
    uint32_t count;                 /* number of units */
};
/* Capacity of a device of a storage class. */
#define KW_IOC_GEOMETRY KW_IOR('K', 1, struct kw_ioc_geometry)
/* Returns when all data written so far are on the medium or on the wire. */
#define KW_IOC_SYNC     KW_IO('K', 2)

#if KW_CFG_DRIVER_MODEL
/* ---- driver --------------------------------------------------------------------------------------- */
/* One const object per driver, named kw_drv_<driver>: 13 pointers = 52 bytes. Initialise it with member names
 * (.probe = ...). The comments name the context in which the driver core calls each function. */
struct kw_driver {
    /* Mandatory: never NULL. kw_drv_init_ok() and its neighbours below are the defaults. */
    int  (*init)(void);                                 /* once per driver, before its first probe. boot or thread */
    int  (*open)(struct kw_ofile *f);                   /* thread. KW_OK or < 0: the file stays closed */
    int  (*close)(struct kw_ofile *f);                  /* thread, in every state of the device */
    int  (*read)(struct kw_ofile *f, void *buf, uint32_t len);         /* thread. Bytes read or < 0 */
    int  (*write)(struct kw_ofile *f, const void *buf, uint32_t len);  /* thread. Bytes written or < 0 */
    int  (*ioctl)(struct kw_ofile *f, uint32_t cmd, void *arg);        /* thread. 0 or < 0 */
    /* Optional: NULL = nothing to do. A driver with a mutex or with kw_drv_wait() needs suspend and remove. */
    void (*exit)(void);                                 /* once, after the last remove (loadable drivers). thread */
    int  (*probe)(const struct kw_device *dev);         /* once per device. boot or thread; its lines are off.
                                                         * KW_ENODEV: the device is not there, not an error */
    void (*remove)(const struct kw_device *dev);        /* thread (boot after a probe at boot whose line was refused);
                                                         * lines off; must not fail, also after a failed resume */
    int  (*suspend)(const struct kw_device *dev);       /* thread; lines still on; < 0 refuses */
    int  (*resume)(const struct kw_device *dev);        /* thread; lines off; like probe: the hardware may have lost
                                                         * its state */
    int  (*isr)(const struct kw_device *dev);           /* interrupt: every line of the device, and the polling of
                                                         * kw_drv_wait(). 1 = it had work, 0 = none */
    const void *class_ops;                              /* const struct kw_<class>_ops *, or NULL */
};

/* Defaults for the mandatory callbacks: they do nothing and may be called in any context. */
int kw_drv_init_ok(void);                                                   /* .init: KW_OK */
int kw_drv_open_ok(struct kw_ofile *f);                                     /* .open and .close: KW_OK */
int kw_drv_read_nosup(struct kw_ofile *f, void *buf, uint32_t len);         /* .read: KW_ENOTSUP */
int kw_drv_write_nosup(struct kw_ofile *f, const void *buf, uint32_t len);  /* .write: KW_ENOTSUP */
int kw_drv_ioctl_nosup(struct kw_ofile *f, uint32_t cmd, void *arg);        /* .ioctl: KW_ENOTSUP */

/* ---- device --------------------------------------------------------------------------------------- */
/* Mutable part of a device: 4 bytes of zero-initialised RAM. For the driver core; others use the calls below. */
struct kw_devstate {
    uint8_t state;      /* KW_DEV_*: written by the driver core only */
    uint8_t flags;      /* KW_DEV_F_*: written under the core lock */
    uint8_t refs;       /* open files + kw_dev_get() references: written under the core lock */
    int8_t  err;        /* why the device is KW_DEV_FAILED */
};
/* Values of kw_devstate.state. */
#define KW_DEV_UNBOUND   0u     /* no driver yet, or not probed yet */
#define KW_DEV_STARTING  1u     /* probe() or resume() is running */
#define KW_DEV_READY     2u     /* the only state in which the device is used */
#define KW_DEV_STOPPING  3u     /* suspend() or remove() is running */
#define KW_DEV_SUSPENDED 4u     /* until kw_pm_resume() */
#define KW_DEV_FAILED    5u     /* probe() or resume() failed, or a line was refused: kw_dev_error() */
/* Bits of kw_devstate.flags. */
#define KW_DEV_F_IRQ     0x01u  /* its interrupt lines are on: waits block instead of polling */

/* Const part: 16 bytes, written by the devicetree generator as kw_dev_<label>. A device that waits for a loadable
 * driver is the same structure in RAM. */
struct kw_device {
    const struct kw_driver *drv;    /* NULL: waits for a loadable driver */
    const void *cfg;                /* const struct <driver>_cfg *; NULL if the binding has no fields */
    void *data;                     /* struct <driver>_data *, zeroed RAM; NULL if the driver has none */
    struct kw_devstate *state;
};

/* ---- generated tables (devicetree_generated.c) ---------------------------------------------------- */
/* One name below /dev: 8 bytes. */
struct kw_devname {
    const char *name;
    const struct kw_device *dev;
};
/* One device that waits for a loadable driver: 12 bytes. */
struct kw_unbound {
    uint32_t compat;                /* KW_DT_COMPAT_<DRIVER> */
    struct kw_device *dev;
    uint8_t class_ops;              /* number of mandatory operations of its class */
};
#define KW_IRQ_NO_DEVICE    0xFFu   /* entry of kw_irq_dev[]: no device on this line */
#define KW_DEV_CF_ALWAYS_ON 0x01u   /* bit of kw_dev_cflags[]: kw_pm_suspend() leaves the device on */
/* Alignment in bytes of the RAM that the firmware reserves for the data of a loadable driver ("data-words" of its
 * binding). */
#define KW_DEV_DATA_ALIGN   (KW_CFG_DMA_CACHE_LINE > 8 ? KW_CFG_DMA_CACHE_LINE : 8)

/* ---- life cycle ----------------------------------------------------------------------------------- */
/* Probes the devices of one phase in table order, providers first. phase 0: the early devices; boot, on the boot core,
 * nothing blocks. phase 1: all others; thread. Returns the number of devices that failed (not counted: devices that
 * are absent, KW_ENODEV, and devices that need a failed one), or KW_EBUSY: another sequence is running. */
int kw_dev_init(uint32_t phase);

/* Returns the state of the device, KW_DEV_*. It may change right after. Any context. */
static inline uint32_t kw_dev_state(const struct kw_device *dev) { return dev->state->state; }
/* Returns 1 if the device is KW_DEV_READY, else 0. A driver asks after it has taken its lock: suspend() and remove()
 * take the same lock, so the answer holds until it is released. Any context. */
static inline int kw_dev_is_ready(const struct kw_device *dev) { return dev->state->state == KW_DEV_READY; }
/* Returns the error (< 0) of a device that is KW_DEV_FAILED. Any context. */
static inline int kw_dev_error(const struct kw_device *dev) { return dev->state->err; }

/* Returns the device with this /dev name (without "/dev/"), or NULL. class_id: KW_CLASS_* of kw/class.h, then a device
 * of another class is NULL, too; 0: any class. Built-in code uses the generated symbols instead. Any context. */
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id);
/* The same for a device of any class. */
static inline const struct kw_device *kw_dev_find(const char *name) { return kw_dev_find_class(name, 0u); }

/* Takes a reference: until kw_dev_put() the driver of the device cannot be unregistered, so its module stays loaded.
 * The device can still be suspended: calls then answer KW_ENODEV. An open file holds a reference, too. KW_OK;
 * KW_ENODEV: the device is not ready; KW_EBUSY: 255 references exist. Thread or interrupt. */
int  kw_dev_get(const struct kw_device *dev);
/* Gives back one reference of kw_dev_get(). Thread or interrupt. */
void kw_dev_put(const struct kw_device *dev);

/* ---- file calls ----------------------------------------------------------------------------------- */
/* All in thread context. A file that is not open, also after an open that failed: KW_EINVAL. A device that is not
 * ready: KW_ENODEV, except for kw_dev_close(). Everything else is the result of the driver. */

/* Opens the device: fills in *f (dev, pos, priv, flags) and takes a reference. `flags`: for the driver, as the POSIX
 * layer defines them. KW_OK or < 0: *f is closed. */
int kw_dev_open(const struct kw_device *dev, struct kw_ofile *f, uint32_t flags);
/* Closes the file in every state of the device. Returns the result of the driver; the file is closed in any case. */
int kw_dev_close(struct kw_ofile *f);
/* Reads up to `len` bytes. Returns the number of bytes, 0 at the end, or < 0. */
int kw_dev_read(struct kw_ofile *f, void *buf, uint32_t len);
/* Writes up to `len` bytes. Returns the number of bytes taken, or < 0. */
int kw_dev_write(struct kw_ofile *f, const void *buf, uint32_t len);
/* Runs command `cmd` (KW_IOC()); `arg` points to KW_IOC_SIZE(cmd) bytes, or is NULL if that is 0. Returns 0 or < 0. */
int kw_dev_ioctl(struct kw_ofile *f, uint32_t cmd, void *arg);

/* ---- power management ----------------------------------------------------------------------------- */
/* Suspends every ready device but the always-on ones, consumers first. KW_OK; else the first refusal: what was
 * suspended has been resumed; KW_EBUSY: another sequence is running. Thread. */
int kw_pm_suspend(void);
/* Resumes every suspended device, providers first. Returns the number of devices that failed, or KW_EBUSY: another
 * sequence is running. Thread. */
int kw_pm_resume(void);

/* ---- drivers in loadable modules ------------------------------------------------------------------ */
#if KW_CFG_DRIVER_MODULES
/* Binds a loadable driver to every waiting device with the id `compat` (KW_DT_COMPAT_<DRIVER>) whose providers are
 * ready. init() runs before the first probe unless a device is bound to the driver already. KW_OK: at least one more
 * device is bound. Otherwise nothing new is bound, exit() was called if init() ran here, and the result is
 *   KW_EINVAL   a mandatory callback or class operation is NULL
 *   KW_EEXIST   all devices with this id are bound already
 *   KW_ENODEV   there is no device with this id, or its providers are not ready
 *   KW_EBUSY    another sequence is running
 *   other       the first error of init() or probe()
 * A device whose probe failed is KW_DEV_FAILED and is tried again by the next call. Thread.
 * The driver of a class calls kw_<class>_driver_register() instead (same contract): its export key covers the
 * operations table of the class. */
int kw_driver_register(const struct kw_driver *drv, uint32_t compat);
/* Calls remove() for all devices of the driver in reverse probe order, then exit(). KW_OK; KW_EBUSY: one of them is
 * open, referenced, suspended or needed by a bound device of another driver, and nothing has changed; KW_ENODEV: no
 * device is bound to it. Thread. */
int kw_driver_unregister(const struct kw_driver *drv);
/* The same for every driver object that lies in [lo, hi), all or nothing: for the module loader, before the module's
 * exit(). KW_OK also when no device is bound to such a driver. Thread. */
int kw_driver_unregister_range(const void *lo, const void *hi);
#else
static inline int kw_driver_unregister_range(const void *lo, const void *hi) { (void)lo; (void)hi; return KW_OK; }
#endif

/* ---- interrupts ----------------------------------------------------------------------------------- */
/* Interrupt lines belong to the driver core; a driver never switches one. They go on when probe() or resume() has
 * succeeded, and off, with no handler left running, after suspend() and before remove(). A line or priority that the
 * controller refuses fails the device; if probe() had succeeded, the core then calls remove(). Inside probe(),
 * resume() and remove() kw_drv_wait() polls. */

/* Serves an external line: calls isr() of the device on it. For the interrupt entry of the architecture: interrupt, on
 * core KW_CFG_IRQ_CORE. A line without a handler, or whose handler reports "no work" KW_IRQ_IDLE_LIMIT times in a row
 * (counted per line, from zero whenever the core switches the line on), is disabled and counted; on a board with lines
 * of hardware without a driver, kw_soc_irq() of kw/drv_arch.h is asked first. */
void kw_irq_dispatch(uint32_t line);
#define KW_IRQ_IDLE_LIMIT 100u
extern uint32_t kw_irq_spurious;        /* number of lines that were disabled for that reason */
extern uint16_t kw_irq_spurious_line;   /* the last one */

/* ---- for class headers ---------------------------------------------------------------------------- */
/* KW_CLASS_OPS(dev, type): the class operations, const type *, of a device that is bound to a driver. Any context.
 * With KW_CFG_DRIVER_DEBUG a call to a device that is not ready is counted, and made all the same: the driver answers
 * KW_ENODEV. Not in a module build: a module needs no export for it and loads into either kind of firmware. */
#if KW_CFG_DRIVER_DEBUG && !defined(KW_MODULE_BUILD)
extern uint32_t kw_dev_unready_calls;               /* class calls to devices that were not ready */
extern const struct kw_device *kw_dev_unready_last; /* the device of the last one */
/* Behind KW_CLASS_OPS(): counts, and returns dev->drv->class_ops. Any context. */
const void *kw_dev_class_ops(const struct kw_device *dev);
#define KW_CLASS_OPS(dev, type) ((const type *)kw_dev_class_ops(dev))
#else
#define KW_CLASS_OPS(dev, type) ((const type *)(dev)->drv->class_ops)
#endif

#endif /* KW_CFG_DRIVER_MODEL */

#endif /* KW_DEVICE_H */
