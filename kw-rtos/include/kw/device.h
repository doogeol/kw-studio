/* kw-rtos driver model: driver objects, device objects and the calls of the driver core.
 *
 * A device is used by the functions of its class (kw/drivers/<class>.h), which jump through the table that hangs on the
 * device: dev->api->op(dev, ...). There is no common open, read, write or ioctl.
 *
 * With KW_CFG_DRIVER_MODEL = 0 (a firmware without drivers) only the two references struct kw_clk_ref and struct kw_res
 * are left, and struct kw_device is an incomplete type.
 *
 * Contexts in the comments: "boot" is the time before the calling core schedules, "thread" a thread with interrupts
 * enabled, "interrupt" an interrupt handler, "any" all of them, also with interrupts masked. Sizes are those of a
 * 32-bit target. doc/drivers.md is the guide for driver authors. */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/linker.h>
#include <kw/kw_atomic.h>              /* kw_smp_mb() */

struct kw_device;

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

#if KW_CFG_DRIVER_MODEL
/* ---- driver --------------------------------------------------------------------------------------- */
/* One const object per driver, named kw_drv_<driver>: 6 pointers = 24 bytes. It holds the life cycle only; what the
 * device can do stands in the table `api`. Initialise it with member names (.probe = ...). The comments name the context
 * in which the driver core calls each function. NULL is allowed where they say so. A driver with a mutex or with
 * kw_drv_wait() needs suspend and remove. */
struct kw_driver {
    int  (*isr)(const struct kw_device *dev);           /* interrupt: every line of the device, and the polling of
                                                         * kw_drv_wait(). 1 = it had work, 0 = none. NULL only if the
                                                         * devices have no line (the binding has no "isr": true) */
    int  (*probe)(const struct kw_device *dev);         /* the init function of a device: once per device. boot or
                                                         * thread; its lines are off. KW_OK, KW_ENODEV: the device is not
                                                         * there, not an error; other < 0: it does not work. Never NULL */
    void (*remove)(const struct kw_device *dev);        /* thread (boot after a probe at boot whose line was refused);
                                                         * lines off; must not fail, also after a failed resume.
                                                         * NULL = nothing to do */
    int  (*suspend)(const struct kw_device *dev);       /* thread; lines still on; < 0 refuses. NULL = nothing to do */
    int  (*resume)(const struct kw_device *dev);        /* thread; lines off; like probe: the hardware may have lost
                                                         * its state. NULL = nothing to do */
    const void *api;                                    /* &<driver>_api, a const struct kw_<class>_ops with the
                                                         * mandatory operations of the class; NULL for class none */
};

/* ---- device --------------------------------------------------------------------------------------- */
/* Mutable part of a device: 4 bytes of zero-initialised RAM. For the driver core; others use the calls below. */
struct kw_devstate {
    uint8_t state;      /* KW_DEV_*: written by the driver core only */
    uint8_t flags;      /* KW_DEV_F_*: written under the core lock */
    uint8_t refs;       /* kw_dev_get() references: written under the core lock */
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

/* Const part: 20 bytes, written by the devicetree generator as kw_dev_<label>. A device that waits for a loadable
 * driver is the same structure in RAM; the driver core writes `api` and `drv`, always both. */
struct kw_device {
    const void *api;                /* const struct kw_<class>_ops * of the driver that serves the device: what the class
                                     * functions jump through. kw_api_none while the device waits for a loadable driver.
                                     * NULL only with a driver of class none, which has no class function */
    const void *cfg;                /* const struct <driver>_cfg *; NULL if the binding has no fields */
    void *data;                     /* struct <driver>_data *, NULL if the driver has none. RAM that is zero before every
                                     * probe() of a loadable driver, but for the part that its class keeps
                                     * (kw_drv_class_part() in kw/drv_os.h); for a built-in one zero at reset */
    struct kw_devstate *state;
    const struct kw_driver *drv;    /* NULL: waits for a loadable driver */
};

/* Table of a device that waits for a loadable driver: every entry is one function that returns KW_ENODEV, so a class call
 * on such a device is refused instead of jumping to address 0. A class function that returns uint32_t gives 0xFFFFFFF2
 * then, not what its contract says for "unknown": call kw_dev_get() before the first use of a device that a loadable
 * driver may serve. Exists only in images with such a device (KW_DT_NUM_UNBOUND > 0). */
#define KW_API_NONE_OPS 16u         /* its entries: the most operations that the table of a class can have. The core of
                                     * every class asserts that its table is not longer */
extern const void *const kw_api_none[KW_API_NONE_OPS];

/* ---- generated tables (devicetree_generated.c) ---------------------------------------------------- */
/* One alias of the devicetree, for kw_dev_find(): 8 bytes. */
struct kw_devname {
    const char *name;
    const struct kw_device *dev;
};
/* One device that waits for a loadable driver: 12 bytes. */
struct kw_unbound {
    uint32_t compat;                /* KW_DT_COMPAT_<DRIVER> */
    struct kw_device *dev;
    uint8_t api_ops;                /* number of mandatory operations of its class, 0 for class none: checked in drv->api */
    uint16_t data_bytes;            /* size of what dev->data points at, 0 without data: cleared before every probe() */
};
#define KW_DEV_CF_ALWAYS_ON 0x01u   /* bit of kw_dev_cflags[]: kw_pm_suspend() leaves the device on */
/* Alignment in bytes of the RAM that the firmware reserves for the data of a loadable driver ("data-words" of its
 * binding). */
#define KW_DEV_DATA_ALIGN   (KW_CFG_DMA_CACHE_LINE > 8 ? KW_CFG_DMA_CACHE_LINE : 8)

/* ---- life cycle ----------------------------------------------------------------------------------- */
/* Probes the devices of one phase in table order, providers first. phase 0: the early devices; boot, on the boot core,
 * nothing blocks. phase 1: all others; thread. Returns the number of devices that failed (not counted: devices that
 * are absent, KW_ENODEV, and devices that need a failed one), or KW_EBUSY: another sequence is running. */
int kw_dev_init(uint32_t phase);

/* The next three are read in place by built-in code and are real functions for a module (KW_THIN in kw/linker.h). */
/* Returns the state of the device, KW_DEV_*. It may change right after. Any context. */
KW_THIN uint32_t kw_dev_state(const struct kw_device *dev);
/* Returns 1 if the device is KW_DEV_READY, else 0. An operation asks twice: before it takes the lock of the driver, which
 * probe() has created if the device was ever ready, and under the lock: suspend() and remove() take it, too, so that
 * answer holds until it is released. Any context. */
KW_THIN int kw_dev_is_ready(const struct kw_device *dev);
/* Returns the error (< 0) of a device that is KW_DEV_FAILED. Who has found that state gets the error, also while a sequence
 * on another core tries the device again; 0 once that has made it ready, or its driver is gone. Any context. */
KW_THIN int kw_dev_error(const struct kw_device *dev);
#ifndef KW_MODULE_BUILD
KW_THIN uint32_t kw_dev_state(const struct kw_device *dev) { return dev->state->state; }
KW_THIN int kw_dev_is_ready(const struct kw_device *dev) { return dev->state->state == KW_DEV_READY; }
KW_THIN int kw_dev_error(const struct kw_device *dev)
{
    kw_smp_mb();                        /* the state that the caller has read comes first */
    return dev->state->err;
}
#endif

/* Returns the device with this alias (a name of /aliases in the devicetree), or NULL. class_id: KW_CLASS_* of kw/class.h,
 * then a device of another class is NULL, too; 0: any class. Built-in code uses the generated symbols instead; a module
 * calls it once at its start. Any context. */
const struct kw_device *kw_dev_find_class(const char *name, uint32_t class_id);
/* The same for a device of any class. */
static inline const struct kw_device *kw_dev_find(const char *name) { return kw_dev_find_class(name, 0u); }

#if KW_CFG_MODULES || defined(KW_MODULE_BUILD)
/* What kw_dev_get() and kw_dev_put() below are in the code of a module, which passes an address of its own: the driver core
 * notes the reference under the module that contains `self`, any address inside it. A return address would not tell who
 * calls: a call at the end of a function is a jump on ARMv7-M, in a module and in the firmware alike. */
/* Takes a reference. Results of kw_dev_get(), and KW_EINVAL: `self` lies in no module. Any context. */
int  kw_dev_get_from(const struct kw_device *dev, const void *self);
/* Gives back a reference that this module holds on this device; if it holds none, nothing changes. Any context. */
void kw_dev_put_from(const struct kw_device *dev, const void *self);
#endif

#ifdef KW_MODULE_BUILD
extern const char __kwm_self[];         /* scripts/kwmod.ld: start of the image of this module */
#define KW_DEV_REF_ static inline __attribute__((always_inline))
#else
#define KW_DEV_REF_
#endif
/* Takes a reference: until kw_dev_put() the driver of the device cannot be unregistered, so its module stays loaded. For
 * the user of a device that a loadable driver may serve: once before its first class call. The device can still be
 * suspended: calls then answer KW_ENODEV. KW_OK; KW_ENODEV: the device is not ready, or waits for its driver; KW_EBUSY:
 * 255 references exist; KW_ENOMEM, only in the code of a module: modules hold 8 references already.
 * The references of the firmware are only counted. Those of a module are noted under it, whatever thread or handler runs
 * its code, and its unload gives back what it has forgotten. Any context. */
KW_DEV_REF_ int kw_dev_get(const struct kw_device *dev);
/* Gives back one reference of kw_dev_get(); a module only one that it holds itself. Any context. */
KW_DEV_REF_ void kw_dev_put(const struct kw_device *dev);
#ifdef KW_MODULE_BUILD
KW_DEV_REF_ int kw_dev_get(const struct kw_device *dev) { return kw_dev_get_from(dev, __kwm_self); }
KW_DEV_REF_ void kw_dev_put(const struct kw_device *dev) { kw_dev_put_from(dev, __kwm_self); }
#endif
#undef KW_DEV_REF_

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* ---- for the unload of a module ------------------------------------------------------------------- */
/* Both take the address range [lo, hi) of the block of the module. For the module loader. Thread. */

/* When no thread of the module is left: gives back every reference that its code still holds. Returns their number. */
uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi);
/* While threads of the module may still run, behind kw_driver_unregister_range(): cancels what would call into the module
 * later: receive callbacks (class serial), targets (i2c), channels (dma), alarms of timers. Returns their number. A
 * result other than 0 means "ask again": a callback may still be on its way, or belongs to a device that is suspended,
 * where it can only be cancelled after kw_pm_resume(). */
uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi);
#endif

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
 * ready: the table of the driver is hung on the device, then probe() runs. KW_OK: at least one more device is bound.
 * Otherwise nothing new is bound and the result is
 *   KW_EINVAL   no probe(), no table or a mandatory operation of the class is NULL, a table for a device of class none, or
 *               the device has interrupt lines and the driver no isr(): found before any probe() of the device
 *   KW_EEXIST   the driver serves a device since an earlier call, and there is no other one for it now
 *   KW_ENODEV   the driver serves no device: there is none with this id, each is bound to another driver, or its
 *               providers are not ready
 *   KW_EBUSY    another sequence is running
 *   other       the first error of probe()
 * A device whose probe failed is KW_DEV_FAILED and is tried again by the next call. The data of the device is cleared
 * before every probe(). Thread.
 * The driver of a class calls kw_<class>_driver_register() instead (same contract): its export key covers the
 * operations table of the class. */
int kw_driver_register(const struct kw_driver *drv, uint32_t compat);
/* Calls remove() for all devices of the driver in reverse probe order; they wait for a driver again. KW_OK; KW_EINVAL: drv is
 * NULL; KW_ENODEV: no device is bound to it; KW_EBUSY: the driver must stay loaded, because
 *   - one of its devices is referenced, suspended or needed by a bound device of another driver, or another sequence is
 *     running: nothing has changed;
 *   - or a thread still owns the lock of the class of a device (kw_drv_class_part() in kw/drv_os.h) or waits for it,
 *     KW_CFG_MOD_KILL_WAIT_MS after remove(): the devices are KW_DEV_FAILED with this error and stay bound until a later
 *     call finds that the thread has left.
 * Thread. */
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

/* Serves an external line: calls isr() of the device on it (kw_irq_devs[]). For the interrupt entry of the architecture:
 * interrupt, on core KW_CFG_IRQ_CORE, for a line that is on: a device whose lines are off may have no driver, and the
 * dispatch does not ask. A line without a device, or whose handler reports "no work" KW_IRQ_IDLE_LIMIT times in a row
 * (counted per line, from zero whenever the core switches the line on), is disabled and counted; on a board with lines
 * of hardware without a driver, kw_soc_irq() of kw/drv_arch.h is asked first. */
void kw_irq_dispatch(uint32_t line);
#define KW_IRQ_IDLE_LIMIT 100u
extern uint32_t kw_irq_spurious;        /* number of lines that were disabled for that reason */
extern uint16_t kw_irq_spurious_line;   /* the last one */

/* ---- for class headers and class cores ------------------------------------------------------------ */
/* KW_API(dev, type): the operations of the device, const type * (type: struct kw_<class>_ops). A class function is one jump
 * through it, KW_API(dev, struct kw_x_ops)->go(dev), and does not ask for the state: the driver does, under its lock. Any
 * context.
 * With KW_CFG_DRIVER_DEBUG a call to a device that is not ready is counted, and made all the same. Not in a module build:
 * a module calls the real class functions of the firmware (KW_THIN in kw/linker.h) and reads no table. */
#if KW_CFG_DRIVER_DEBUG && !defined(KW_MODULE_BUILD)
extern uint32_t kw_dev_unready_calls;               /* class calls to devices that were not ready */
extern const struct kw_device *kw_dev_unready_last; /* the device of the last one */
/* Behind KW_API(): counts, and returns dev->api. Any context. */
const void *kw_dev_api(const struct kw_device *dev);
#define KW_API(dev, type) ((const type *)kw_dev_api(dev))
#else
#define KW_API(dev, type) ((const type *)(dev)->api)
#endif

#endif /* KW_CFG_DRIVER_MODEL */

#endif /* KW_DEVICE_H */
