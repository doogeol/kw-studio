/* kw-bl1: a device object. scripts/kwdtgen.py writes one for every device that the board enables: which driver serves it, and
 * the numbers of its node in the devicetree. A driver needs no registration and no memory for it: polling only, and state, if
 * there is any, lies in statics of the driver, which therefore serves one device. */
#ifndef KW_DEVICE_H
#define KW_DEVICE_H
#include <stdint.h>

struct kw_device {                      /* const; 8 bytes on a 32-bit CPU */
    const void *api;                    /* const struct kw_<class>_ops * of the driver that serves the device */
    const void *cfg;                    /* const struct <driver>_cfg *, written by the generator; never NULL */
};
#define KW_API(dev, type) ((const type *)(dev)->api)
#define KW_INLINE static inline __attribute__((always_inline))

/* Stands for a device the board does not have: declared, never defined. Code behind a KW_DT_* fact that is 0 compiles with it
 * and is dropped; a use that is left over is an error of the linker. */
extern const struct kw_device kw_dev_absent;
#endif
