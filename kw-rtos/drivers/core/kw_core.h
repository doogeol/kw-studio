/* Shared by the files of drivers/core. Of the others only two class cores use it: "timer" for kw_dev_hold_mark(), "serial"
 * for kw_core_lines_off() and kw_core_line_pend(). */
#ifndef KW_CORE_H
#define KW_CORE_H

#include <kw/kw.h>
#include <kw/device.h>

/* Protects the refs and flags bytes of every device, the step of a loadable
 * driver's devices to STOPPING, core_busy and the list of the references that
 * modules hold. Held for a few instructions; never across a callback. */
extern kw_spinlock_t kw_core_lock;

/* The interrupt lines of a device whose probe() or resume() has succeeded go
 * on. KW_OK, or the error of the interrupt controller for a line or a
 * priority it does not have; then no line of the device is on. */
int  kw_core_lines_on(const struct kw_device *dev);
/* The interrupt lines of a device go off: masked, no handler running any
 * more, then the flag. Nothing to do if they are off already. Thread or boot context. */
void kw_core_lines_off(const struct kw_device *dev);
/* Asks for one run of the handler of the device on the first of its lines (kw_arch_irq_pend()); if the lines are off, when
 * they go on. Nothing for a device without lines. Any context, also with a lock held. */
void kw_core_line_pend(const struct kw_device *dev);

/* 1 if the device has an interrupt line, else 0. Any context. */
int  kw_core_has_lines(const struct kw_device *dev);

#if KW_CFG_MODULES
/* For the functions of class "timer" that modules call to set an alarm: the
 * module that contains the address `caller`, any address inside it (the
 * callback of the alarm), must hold a reference on the device, which is
 * marked: kw_dev_cb_purge() then cancels the alarm of the device when the
 * module goes. KW_OK, or KW_ENOENT: the module holds none, or `caller` lies
 * in no module. Any context. */
int kw_dev_hold_mark(const struct kw_device *dev, const void *caller);

/* The module loader: address of the block of the module that contains `addr`,
 * at least 4-byte aligned, or NULL. It answers in every context and for a
 * module in every state, from before its init() until its block is freed. */
const void *kw_mod_base(const void *addr);
#endif

#endif /* KW_CORE_H */
