/* kw-rtos: register polling, FIFO helpers, sleeps and waits of drivers. */
#include <kw/drv_os.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>
#include <kw/reg.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(device_drv, "kw/device.h");
KW_EXPORT_HEADER(device_drv, "kw/drv_os.h");
KW_EXPORT_HEADER(device_drv, "kw/reg.h");
KW_EXPORT_HEADER(device_drv, "kw/dma_map.h");
KW_EXPORT_RULE(device_drv, "const " KW_EXPORT_CODES " KW_CFG_DMA_CACHE_LINE "      /* through KW_DMA_ALIGN and kw_dma_map() */
               "KW_DMA_TO_DEVICE KW_DMA_FROM_DEVICE KW_DMA_BIDIRECTIONAL KW_NOTIFY_DRV");
KW_EXPORT_RULE(device_drv, "nofollow kw_thread");               /* struct kw_drv_wait points to it */

/* ---- register polling -------------------------------------------------------------------------------- */
int kw_reg_poll8(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    while ((kw_reg_read8(addr) & mask) != value) {
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;         /* the read above came after the last delay */
        kw_drv_udelay(1u);
    }
    return KW_OK;
}
KW_EXPORT(device_drv, kw_reg_poll8);

int kw_reg_poll16(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    while ((kw_reg_read16(addr) & mask) != value) {
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
    return KW_OK;
}
KW_EXPORT(device_drv, kw_reg_poll16);

int kw_reg_poll32(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    while ((kw_reg_read32(addr) & mask) != value) {
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
    return KW_OK;
}
KW_EXPORT(device_drv, kw_reg_poll32);

/* ---- FIFO registers ---------------------------------------------------------------------------------- */
void kw_reg_read_rep8(uintptr_t addr, uint8_t *buf, uint32_t count)
{
    while (count-- != 0u)
        *buf++ = kw_reg_read8(addr);
}
KW_EXPORT(device_drv, kw_reg_read_rep8);

void kw_reg_write_rep8(uintptr_t addr, const uint8_t *buf, uint32_t count)
{
    while (count-- != 0u)
        kw_reg_write8(addr, *buf++);
}
KW_EXPORT(device_drv, kw_reg_write_rep8);

void kw_reg_read_rep32(uintptr_t addr, uint8_t *buf, uint32_t words)
{
    uint32_t w;

    for (; words != 0u; words--, buf += 4) {
        w = kw_reg_read32(addr);
        buf[0] = (uint8_t)w;
        buf[1] = (uint8_t)(w >> 8);
        buf[2] = (uint8_t)(w >> 16);
        buf[3] = (uint8_t)(w >> 24);
    }
}
KW_EXPORT(device_drv, kw_reg_read_rep32);

void kw_reg_write_rep32(uintptr_t addr, const uint8_t *buf, uint32_t words)
{
    for (; words != 0u; words--, buf += 4)
        kw_reg_write32(addr, (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24));
}
KW_EXPORT(device_drv, kw_reg_write_rep32);

/* ---- sleeps ------------------------------------------------------------------------------------------ */
#define TICK_US (1000000u / KW_CFG_TICK_HZ)

int kw_drv_can_block(void)
{
    uint32_t key = kw_irq_lock();       /* the caller stays on this core until the unlock */
    int yes = KW_ARCH_KEY_UNMASKED(key) && !kw_is_in_isr() && ((kw_cores_online() >> kw_core_id()) & 1u) != 0u;

    kw_irq_unlock(key);
    return yes;
}
KW_EXPORT(device_drv, kw_drv_can_block);

void kw_drv_sleep(uint32_t us)
{
    kw_tick_t now, end;

    if (us != 0u && kw_drv_can_block()) {
        /* Whole ticks, rounded up, plus one for the tick that is already running. */
        end = kw_tick_get() + us / TICK_US + (us % TICK_US != 0u) + 1u;
        while ((now = kw_tick_get()) < end)                 /* kw_thread_wakeup() may end a sleep early */
            if (kw_thread_sleep((uint32_t)(end - now)) != KW_OK)
                break;
        if (now >= end)
            return;
    }
    kw_drv_udelay(us);
}
KW_EXPORT(device_drv, kw_drv_sleep);

/* ---- waits ------------------------------------------------------------------------------------------- */
#if KW_CFG_DRIVER_MODEL
/* Calls the driver's own interrupt handler once per microsecond until the wait is over; the real one must not interrupt
 * it. KW_ETIMEOUT, or the result of the last call: 0 if a real handler has ended the wait meanwhile, on another core. */
static int wait_poll(struct kw_drv_wait *w, const struct kw_device *dev,
                     int (*service)(const struct kw_device *dev), uint32_t timeout_us)
{
    for (;;) {
        uint32_t key = kw_irq_lock();
        int work = service(dev);

        kw_irq_unlock(key);
        if (w->done)
            return work;
        if (timeout_us-- == 0u)
            return KW_ETIMEOUT;
        kw_drv_udelay(1u);
    }
}

uint32_t kw_drv_irq_missed;

/* A blocked wait looks every 20 ms whether the lines of its device are still on. Without loadable drivers they are:
 * suspend() waits for the operation before they go off. */
#if KW_CFG_DRIVER_MODULES
#define LOOK_TICKS       (KW_CFG_TICK_HZ / 50u + 1u)
#define MAX_BLOCK(ticks) ((ticks) < LOOK_TICKS ? (ticks) : LOOK_TICKS)
#else
#define MAX_BLOCK(ticks) (ticks)
#endif

void kw_drv_wait_prepare(struct kw_drv_wait *w, const struct kw_device *dev)
{
    w->done = 0;
    /* Block only where an interrupt can wake a thread: THIS core schedules (a thread never runs on another kind of
     * core), the caller is no handler, the lines of the device are on. Masked interrupts are not asked for here:
     * kw_drv_wait() reports that mistake instead of polling with them masked. */
    w->waiter = (((kw_cores_online() >> kw_core_id()) & 1u) != 0u && !kw_is_in_isr() &&
                 (dev->state->flags & KW_DEV_F_IRQ)) ? kw_thread_self() : NULL;
    kw_smp_mb();                    /* both stores are visible before the hardware is started */
}
KW_EXPORT(device_drv, kw_drv_wait_prepare);

int kw_drv_wait(struct kw_drv_wait *w, const struct kw_device *dev,
                int (*service)(const struct kw_device *dev), uint32_t timeout_us)
{
    uint32_t part, left = 1;        /* ticks until the time-out of a blocked wait; 0: time is up */
    int r = KW_OK;

    if (w->waiter != NULL) {
        /* Whole ticks, plus one for the rest and one for the tick that is already running. */
        left = timeout_us / TICK_US + 2u;
        /* The lines go off when the driver is unregistered: its remove() waits for this operation, whose thread holds no
         * reference (class with a lock). No interrupt comes any more, so the rest is polled. */
        while (!w->done && r != KW_EISR && (dev->state->flags & KW_DEV_F_IRQ)) {
            part = MAX_BLOCK(left);
            r = kw_thread_notify_wait(KW_NOTIFY_DRV, part, NULL);
            if (r == KW_ETIMEOUT && (left -= part) == 0u) {
                timeout_us = 0;     /* one more look at the hardware */
                break;
            }
        }
        w->waiter = NULL;           /* a late interrupt wakes nobody */
        if (r == KW_EISR)
            return r;               /* the caller may not block, and time may stand still for it */
    }
    if (!w->done) {
        r = wait_poll(w, dev, service, timeout_us);
        if (r < 0)
            return r;
        if (left == 0u)             /* it had finished, but the interrupt did not arrive (wrong line number, line masked) */
            kw_drv_irq_missed += (uint32_t)r;
    }
#if KW_CFG_NUM_CORES > 1
    while (w->done == 1u) {         /* a handler on the interrupt core is still inside kw_drv_wake() and uses the */
    }                               /* control block of this thread, which may end soon: do not return before it */
#endif
    /* What the handler has written, on any core, is seen by the caller, who takes no lock after KW_OK. A wait that
     * finds the operation finished already has made no kernel call since the load of w->done. */
    kw_smp_mb();
    return KW_OK;
}
KW_EXPORT(device_drv, kw_drv_wait);

void kw_drv_wake(struct kw_drv_wait *w)
{
    kw_thread_t *t;

    w->done = 1;                    /* before the notification: a thread that wakes up and finds 0 would block again */
    t = w->waiter;
    if (t != NULL)
        (void)kw_thread_notify(t, KW_NOTIFY_DRV);
#if KW_CFG_NUM_CORES > 1
    kw_smp_mb();
    w->done = 2;                    /* the waiting thread is not touched any more: it may go on */
#endif
}
KW_EXPORT(device_drv, kw_drv_wake);
#endif /* KW_CFG_DRIVER_MODEL */

/* A function of the architecture: kw_drv_udelay() is inline in modules, too. */
KW_EXPORT(device_drv, kw_arch_busy_wait);
