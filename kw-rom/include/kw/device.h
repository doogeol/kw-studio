/* kw-rom: the device object. scripts/kwdtgen.py writes one for every device that the board enables, and the structures that
 * the drivers find behind cfg.
 *
 * A device has no state here: a driver keeps what it needs in static variables, so there is one device of each driver. Objects
 * and tables are const, that is, in the ROM. Nothing is initialised by itself: the boot flow calls init where it needs it. */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H
#include <stdint.h>

struct kw_device {
    const void *api;                    /* const struct kw_<class>_ops * of the driver that serves the device */
    const void *cfg;                    /* const struct <driver>_cfg *, never NULL */
};
#define KW_API(dev, type) ((const type *)(dev)->api)
#define KW_INLINE static inline __attribute__((always_inline))

/* The device of a role that the board does not fill. Declared and never defined: code behind a constant that is 0 still
 * compiles, and a use that the compiler could not remove is an error of the linker. */
extern const struct kw_device kw_dev_absent;
#endif
