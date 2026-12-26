/* A one-thread stand-in for the kernel, for deterministic driver tests: an executable that links kw_stub_kernel.c instead
 * of the components kernel and arch_kernel, and brings its own main().
 *
 * It defines, with the prototypes and types of kw/kw.h, exactly the kernel calls that drivers and the driver core may use:
 * kw_irq_lock, kw_irq_unlock, kw_spin_lock, kw_spin_unlock, kw_is_in_isr, kw_cores_online, kw_core_id, kw_thread_self,
 * kw_tick_get, kw_thread_sleep, kw_mutex_init, kw_mutex_lock, kw_mutex_unlock, kw_mutex_idle, kw_thread_notify,
 * kw_thread_notify_wait, kw_timer_init, kw_timer_start, kw_timer_stop (one-shot, 8 at a time; the callback runs where an
 * interrupt would be taken).
 * A driver that needs another one does not link. With KW_CFG_MODULES also the one call of the module loader that the driver
 * core makes, kw_mod_base(). kw_fatal_hook() is weak, as in the kernel: here it counts as a violation and returns.
 *
 * There is ONE host thread and the virtual time of the simulated bus. A thread that "blocks" lets virtual time pass, tick
 * by tick, until it is woken or its time is up. Interrupts of the bus are taken at every unmask, register access and step
 * of time at which the simulated core has them unmasked. Misuse is counted as a violation of the bus: blocking in an
 * interrupt handler, with interrupts masked or with a spinlock held (the call returns KW_EISR, except for a mutex that is
 * free: the kernel grants it), releasing what is not held, taking a spinlock twice, waiting for ever for nothing.
 * kw_thread_sleep() ends after its ticks and never earlier: there is no other thread that could wake the caller. */
#ifndef KW_STUB_KERNEL_H
#define KW_STUB_KERNEL_H

#include <stdint.h>
#include <kw/kw.h>

/* The module loader as the driver core sees it: kw_mod_base() returns `lo` for an address in [lo, hi) of module n (0 or 1),
 * and NULL for every other one, so for all code of a test that names no module. hi == NULL: the module is gone. `lo` is a
 * multiple of 4. kw_stub_reset() does not change it. */
void kw_stub_module(uint32_t n, const void *lo, const void *hi);

/* Boot context: the scheduler does not run, no interrupt is taken, nothing is notified. Connects the stand-in to the bus:
 * call it after kw_sim_bus_reset(). */
void kw_stub_reset(void);
/* From now on the caller is a thread, core 0 is online and interrupts are taken, those that are pending at once. */
void kw_stub_start(void);
/* From now on kw_thread_self() is t (NULL: the one thread) and kw_is_in_isr() is isr: for a hook of the bus that plays another
 * thread, or a handler, in the middle of a call. The hook takes it back with (NULL, 0) before it returns. */
void kw_stub_pretend(kw_thread_t *t, uint32_t isr);
/* Interrupt handlers run since kw_stub_reset(). */
uint32_t kw_stub_isr_count(void);

#endif /* KW_STUB_KERNEL_H */
