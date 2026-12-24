/* Shared by the files of drivers/core, by nobody else. */
#ifndef KW_CORE_H
#define KW_CORE_H

#include "kw/kw.h"
#include "kw/device.h"

/* Protects the refs and flags bytes of every device, the step of a loadable
 * driver's devices to STOPPING, and core_busy. Held for a few instructions;
 * never across a callback. */
extern kw_spinlock_t kw_core_lock;

/* The interrupt lines of a device whose probe() or resume() has succeeded go
 * on. KW_OK, or the error of the interrupt controller for a line or a
 * priority it does not have; then no line of the device is on. */
int  kw_core_lines_on(const struct kw_device *dev);
/* The interrupt lines of a device go off: masked, no handler running any
 * more, then the flag. Thread or boot context. */
void kw_core_lines_off(const struct kw_device *dev);

#endif /* KW_CORE_H */
