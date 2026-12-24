/* kw-rtos: what a driver uses from the system: delays, sleeps, locks, waiting for its interrupt handler. Drivers call
 * these instead of the kernel, because they also run before the scheduler starts, where nothing may block: the devices
 * that are marked "early" are probed there.
 *
 * Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the calling
 * core schedules, "any" also an interrupt handler and code with interrupts masked. */
#ifndef KW_DRV_OS_H
#define KW_DRV_OS_H

#include <stdint.h>
#include "kw/device.h"
#include "kw/drv_arch.h"
#include "kw/kw.h"

/* ---- delays --------------------------------------------------------------------------------------- */
/* Spins for at least `us` microseconds. `us` times the core clock in MHz must fit 32 bits. Any context. */
static inline void kw_drv_udelay(uint32_t us) { kw_arch_busy_wait(us); }

/* Returns 1 if the caller may block: it is a thread, interrupts are enabled, no spinlock is held and the kernel runs on
 * its core. Else 0. Any context. */
int kw_drv_can_block(void);
/* Lets at least `us` microseconds pass. Where kw_drv_can_block() is 1 the thread sleeps, in whole ticks: up to two
 * ticks longer. Elsewhere it spins like kw_drv_udelay(), with its limit. For polling a slow device (the erase of a flash
 * memory); under a mutex, never under a spinlock. Any context. */
void kw_drv_sleep(uint32_t us);

/* ---- mutual exclusion ----------------------------------------------------------------------------- */
/* One operation of a device at a time. Lives in the data of the device. */
typedef kw_mutex_t kw_drv_mutex_t;
/* Creates the mutex: once, in probe(). Thread or boot. */
static inline void kw_drv_mutex_init(kw_drv_mutex_t *m)   { kw_mutex_init(m); }
/* The same for a mutex that threads take WITHOUT a reference on the device: the lock of a class core, in the part of the
 * device's data that every driver of the class has at the same place. Such a thread may still wait for it, or already own
 * it, when a loadable driver has been removed and the next one is probed. So it is created by the first probe() of the
 * device only, which finds the memory zeroed, and lives as long as the firmware. Thread or boot. */
static inline void kw_drv_mutex_init_once(kw_drv_mutex_t *m)
{
    if (m->waitq.next == NULL)
        kw_mutex_init(m);
}
/* Takes the mutex and waits for it as long as needed. KW_OK: the caller owns it. KW_EISR: it does NOT, because the mutex
 * is taken and the caller may not block (interrupts masked, spinlock held). The result must be used. Thread, or boot
 * where nobody else holds it. */
__attribute__((warn_unused_result))
static inline int kw_drv_mutex_lock(kw_drv_mutex_t *m)    { return kw_mutex_lock(m, KW_FOREVER); }
/* Releases the mutex; the caller owns it. Thread or boot. */
static inline void kw_drv_mutex_unlock(kw_drv_mutex_t *m) { (void)kw_mutex_unlock(m); }

/* Protects data that the interrupt handler shares with threads. All zero = free: needs no initialisation. */
typedef kw_spinlock_t kw_drv_spin_t;
/* Masks interrupts on this core and takes the lock. Hold it for a few instructions, never across a wait. Returns the key
 * for kw_drv_spin_unlock(). Any context. */
static inline uint32_t kw_drv_spin_lock(kw_drv_spin_t *l)            { return kw_spin_lock(l); }
/* Releases the lock and restores the interrupt mask; `k`: from kw_drv_spin_lock(). Any context. */
static inline void kw_drv_spin_unlock(kw_drv_spin_t *l, uint32_t k)  { kw_spin_unlock(l, k); }

#if KW_CFG_DRIVER_MODEL
/* ---- waiting for the interrupt handler ------------------------------------------------------------ */
/* State of one wait, in the data of the device: 8 bytes. Only the calls below touch it. */
struct kw_drv_wait {
    kw_thread_t *waiter;                /* thread that will block in kw_drv_wait(), or NULL: poll */
    volatile uint8_t done;
};
#define KW_NOTIFY_DRV 0x80000000u       /* thread notification bit 31: reserved for kw_drv_wait() */
/* Number of waits that ended because their last look at the hardware found it finished, although the lines of the device
 * were on: an interrupt did not arrive (wrong line number, line masked), or it came in the same moment as the time-out. */
extern uint32_t kw_drv_irq_missed;

/* The protocol, with the mutex of the device held:
 *
 *     kw_drv_wait_prepare(&d->wait, dev);
 *     <start the hardware operation>
 *     r = kw_drv_wait(&d->wait, dev, xxx_isr, timeout_us);
 *     if (r != KW_OK) {
 *         key = kw_drv_spin_lock(&d->irq_lock);
 *         <stop the operation and clear its interrupt cause>
 *         kw_drv_spin_unlock(&d->irq_lock, key);
 *     }
 *
 * The interrupt handler takes the same spinlock before it reads the cause and releases it after kw_drv_wake(). Without
 * that a late completion could end the next wait (doc/drivers.md, rules 5 and 7). */

/* Arms the wait, before the operation is started. Thread or boot. */
void kw_drv_wait_prepare(struct kw_drv_wait *w, const struct kw_device *dev);
/* Waits until kw_drv_wake(w) has been called. `service` is the interrupt handler of the driver. The thread blocks when it
 * can: its core schedules, the caller is no handler, the interrupt lines of the device are on. Otherwise (boot, probe,
 * resume, remove) service(dev) is called once per microsecond; so it goes on, too, when the driver is unregistered while
 * the thread is blocked here, which it notices within 20 ms. KW_OK; KW_ETIMEOUT, never earlier
 * than `timeout_us` microseconds and after a last look with service(dev); KW_EISR: the caller has interrupts masked or
 * holds a spinlock, which is a mistake. After anything but KW_OK the operation still runs: stop it. Thread or boot. */
int  kw_drv_wait(struct kw_drv_wait *w, const struct kw_device *dev,
                 int (*service)(const struct kw_device *dev), uint32_t timeout_us);
/* Ends the wait: the operation is complete, successful or not. For the interrupt handler. Any context. */
void kw_drv_wake(struct kw_drv_wait *w);
#endif /* KW_CFG_DRIVER_MODEL */

#endif /* KW_DRV_OS_H */
