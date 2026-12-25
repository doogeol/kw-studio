/* Class core "serial": the lock of a port, its rings, its receive callback, polled output.
 *
 * Every access to the hardware goes through the table of the driver, with the port lock held and behind a readiness test
 * made under that lock. So a status check and the data access behind it are one step for everybody else, and after
 * kw_serial_port_stop() nobody touches the hardware. The one exception is the fault output in console.c. At most
 * KW_SERIAL_BURST bytes move in one hold of the lock, which bounds the time with masked interrupts.
 *
 * No wake-up is lost, because every token of the two semaphores means "look at the port again":
 *   receive   a reader blocks only after it has found the ring empty under the lock; every byte that is stored later is
 *             followed by a token. One token stands for a whole burst: a reader that has used it up and leaves bytes behind
 *             gives it back for the next one.
 *   transmit  only the holder of tx_lock waits for tx_sem. It sets tx_wait when its put stored nothing, that is while the
 *             ring is full; the service looks at the flag after every burst and gives the token when half of the ring is
 *             free.
 * tests/drivers/serial/tx_wait_model.py runs the transmit path through every interleaving. */
#include "devicetree_generated.h"
#include "core/kw_core.h"
#include <kw/class.h>
#include <kw/drivers/serial.h>
#include <kw/kw_export.h>
#include <kw/kw_fault.h>

#define RX_RING (KW_CFG_SERIAL_RX_RING > 0)
#define TX_RING (KW_CFG_SERIAL_TX_RING > 0)

#define RX_BAD (KW_UART_RX_FRAME | KW_UART_RX_PARITY | KW_UART_RX_BREAK)

/* A polled write gives up when the transmitter has taken nothing for POLL_TIMEOUT_US: flow control, a dead line. That is
 * two bytes at 1200 baud. */
#define POLL_STEP_US    50u
#define POLL_TIMEOUT_US 20000u

/* One step of kw_serial_flush(): a millisecond, or a tick that is longer. */
#define FLUSH_STEP_MS (KW_CFG_TICK_HZ >= 1000 ? 1u : 1000u / KW_CFG_TICK_HZ)

/* A line that is held by flow control must not make a change of the settings impossible. A writer that is kept out waits a
 * little longer than that and then goes on: the thread that changes them may have been killed. */
#define CONFIG_WAIT_MS 100u
#define CONFIG_TICKS   KW_MS(CONFIG_WAIT_MS + 20u)

/* A class call on a device that waits for a loadable driver finds kw_api_none[] in the place of the table. */
_Static_assert(sizeof(struct kw_serial_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");
_Static_assert(sizeof(struct kw_uart_config) == 8u && sizeof(struct kw_uart_stats) == 8u, "part of the interface of modules");

static uint32_t least(uint32_t a, uint32_t b) { return a < b ? a : b; }

/* ---- receive --------------------------------------------------------------------------------------- */
static void count(uint16_t *counter, uint32_t n)
{
    *counter = (uint16_t)least(*counter + n, 0xFFFFu);
}

/* Counts what the driver reported about the last byte of a burst. Returns 1 if that byte is damaged, else 0. Lock held. */
static uint32_t rx_status(struct kw_serial_port *p, uint32_t status)
{
    uint32_t bad = (status & RX_BAD) != 0u;

    if (status != 0u) {
        count(&p->rx_overruns, (status & KW_UART_RX_OVERRUN) != 0u);
        count(&p->rx_errors, bad);
    }
    return bad;
}

/* The one rule for the receive interrupt: on with a receive ring or a callback. Lock held. Not inlined: it is not
 * on the way of a byte. */
static void __attribute__((noinline)) rx_irq_update(const struct kw_device *dev)
{
    const struct kw_serial_port *p = dev->data;

    if ((p->flags & KW_SERIAL_PF_IRQ) != 0u)
        kw_uart_rx_irq(dev, RX_RING || p->rx_cb != NULL);
}

void kw_serial_rx_service(const struct kw_device *dev)
{
    struct kw_serial_port *p = dev->data;
    uint8_t b[KW_SERIAL_BURST];
    uint32_t status = 0, key, n, bad, i;
    kw_serial_rx_cb_t cb;
    void *arg;
#if RX_RING
    uint32_t put = 0;
#endif

    key = kw_drv_spin_lock(&p->lock);
#if !RX_RING
    if (p->rx_cb == NULL) {             /* removed since the handler was entered: the bytes wait in the FIFO for a reader */
        rx_irq_update(dev);             /* off: the removal has not done it on a port that is being stopped */
        kw_drv_spin_unlock(&p->lock, key);
        return;
    }
#endif
    n = kw_uart_fifo_read(dev, b, KW_SERIAL_BURST, &status);
    bad = rx_status(p, status);
    cb = p->rx_cb;                      /* the pair, under the lock: never a function with the argument of another one */
    arg = p->rx_arg;
    if (cb != NULL && n != 0u)
        p->flags |= KW_SERIAL_PF_IN_CB;
#if RX_RING
    if (cb == NULL && n != 0u) {
        n -= bad;                       /* the damaged byte is the last one */
        put = kw_ring_put(&p->rx_ring, b, n);
        count(&p->rx_dropped, n - put);
    }
#else
    (void)bad;
#endif
    kw_drv_spin_unlock(&p->lock, key);

    if (cb != NULL && n != 0u) {
        for (i = 0; i < n; i++)
            cb(arg, b[i], i == n - 1u ? status : 0u);
        key = kw_drv_spin_lock(&p->lock);
        p->flags &= (uint8_t)~(KW_SERIAL_PF_IN_CB | KW_SERIAL_PF_OLD_CB);
        kw_drv_spin_unlock(&p->lock, key);
    }
#if RX_RING
    /* After every burst, not only when the ring was empty before: a reader on another core may have emptied it since. */
    if (put != 0u)
        (void)kw_sem_give(&p->rx_sem);
#endif
}

int kw_serial_read(const struct kw_device *dev, void *buf, uint32_t len, uint32_t timeout)
{
    struct kw_serial_port *p = dev->data;
    kw_tick_t deadline = kw_tick_get() + timeout;
    uint32_t got = 0, key, want, again, status;
    uint8_t *b = buf;
    int n, r;
#if RX_RING
    uint32_t left = KW_FOREVER;
    int waited = 0;
#endif

    if (len == 0u)
        return KW_EINVAL;
    for (;;) {
        do {
            again = 0;
            want = least(len - got, KW_SERIAL_BURST);
            key = kw_drv_spin_lock(&p->lock);
            if (!kw_dev_is_ready(dev)) {
                n = KW_ENODEV;
            } else if (p->rx_cb != NULL) {
                n = KW_EINVAL;
#if RX_RING
            } else if ((p->flags & KW_SERIAL_PF_IRQ) != 0u) {
                n = (int)kw_ring_get(&p->rx_ring, b + got, want);
#endif
            } else {
                status = 0;
                n = (int)kw_uart_fifo_read(dev, b + got, want, &status);
                if (rx_status(p, status) != 0u) {
                    n--;                /* not delivered; there may be more behind it */
                    again = 1;
                }
            }
            kw_drv_spin_unlock(&p->lock, key);
            if (n > 0)
                got += (uint32_t)n;
        } while ((n == (int)KW_SERIAL_BURST || again != 0u) && got < len);
#if RX_RING
        /* This reader has used up the one token. It hands it on to the next one that is blocked if there is something to see:
         * bytes that it leaves behind, a port that was stopped, a callback that took over. No lock for the look at the ring:
         * bytes that come now bring a token of their own, and one token too many only costs a look. */
        if (waited && (n < 0 || (got != 0u && kw_ring_used(&p->rx_ring) != 0u)))
            (void)kw_sem_give(&p->rx_sem);
#endif
        if (got != 0u)
            return (int)got;
        if (n < 0)
            return n;
        if (timeout == KW_NO_WAIT)
            return KW_EAGAIN;
        if (timeout != KW_FOREVER) {
            kw_tick_t now = kw_tick_get();

            if (now >= deadline)
                return KW_ETIMEOUT;
#if RX_RING
            left = (uint32_t)(deadline - now);
#endif
        }
#if RX_RING
        if ((p->flags & KW_SERIAL_PF_IRQ) != 0u) {
            waited = 1;
            r = kw_sem_take(&p->rx_sem, left);
        } else
#endif
        r = kw_drv_can_block() ? kw_thread_sleep(1) : KW_EISR;
        if (r != KW_OK)
            return r;
    }
}
KW_EXPORT(serial, kw_serial_read);

uint32_t kw_serial_rx_avail(const struct kw_device *dev)
{
#if RX_RING
    const struct kw_serial_port *p = dev->data;

    return kw_ring_used(&p->rx_ring);
#else
    (void)dev;
    return 0;
#endif
}
KW_EXPORT(serial, kw_serial_rx_avail);

void kw_serial_rx_start(const struct kw_device *dev) { kw_core_line_pend(dev); }

/* Changes the pair and waits for the end of the old one. purge: also on a port that is not ready, whose hardware is then left
 * alone. Such a port may be about to stop, with a handler still inside the callback. */
static int rx_cb_change(const struct kw_device *dev, kw_serial_rx_cb_t cb, void *arg, int purge)
{
    struct kw_serial_port *p = dev->data;
    uint32_t key, busy;
    int r = KW_OK, ready;

    key = kw_drv_spin_lock(&p->lock);
    ready = kw_dev_is_ready(dev);
    if (!ready && !purge) {
        r = KW_ENODEV;
    } else if ((p->flags & KW_SERIAL_PF_IRQ) == 0u) {
        r = KW_ENOTSUP;
    } else {
        p->rx_cb = cb;
        p->rx_arg = arg;
        if (ready)
            rx_irq_update(dev);
        if ((p->flags & KW_SERIAL_PF_IN_CB) != 0u)
            p->flags |= KW_SERIAL_PF_OLD_CB;
    }
    kw_drv_spin_unlock(&p->lock, key);
    if (r != KW_OK)
        return r;
#if RX_RING
    (void)kw_sem_give(&p->rx_sem);      /* a blocked reader finds the callback and leaves */
#endif
    /* A handler that took the old pair is perhaps still inside the old function. The mark is for that one entry: waiting
     * for KW_SERIAL_PF_IN_CB would have no end while bytes keep coming, because every later entry sets it again. */
    for (;;) {
        key = kw_drv_spin_lock(&p->lock);
        busy = p->flags & KW_SERIAL_PF_OLD_CB;
        kw_drv_spin_unlock(&p->lock, key);
        if (busy == 0u)
            return KW_OK;
        kw_drv_udelay(1);
    }
}

int kw_serial_set_rx_callback(const struct kw_device *dev, kw_serial_rx_cb_t cb, void *arg)
{
    return rx_cb_change(dev, cb, arg, 0);
}
KW_EXPORT(serial, kw_serial_set_rx_callback);

/* ---- transmit -------------------------------------------------------------------------------------- */
#if TX_RING
/* Offers the oldest bytes of the ring to the driver, in place, and drops what it took. Returns how many. Lock held. */
static uint32_t tx_pump(const struct kw_device *dev)
{
    struct kw_serial_port *p = dev->data;
    uint32_t n;
    const uint8_t *q = kw_ring_span(&p->tx_ring, &n);

    n = kw_uart_fifo_fill(dev, q, least(n, KW_SERIAL_BURST));
    return kw_ring_skip(&p->tx_ring, n);
}
#endif

void kw_serial_tx_start(const struct kw_device *dev)
{
#if TX_RING
    if (((const struct kw_serial_port *)dev->data)->panic == 0u)
        (void)tx_pump(dev);
#else
    (void)dev;
#endif
}

void kw_serial_tx_service(const struct kw_device *dev)
{
    struct kw_serial_port *p = dev->data;
    uint32_t key = kw_drv_spin_lock(&p->lock);
#if TX_RING
    uint32_t used, wake = 0;

    if (p->panic != 0u) {
        kw_uart_tx_irq(dev, 0);         /* the fault output owns the transmitter. It has done this without the lock: a writer
                                         * on another core may have switched the interrupt on again behind it */
    } else {
        (void)tx_pump(dev);
        used = kw_ring_used(&p->tx_ring);
        if (used == 0u)
            kw_uart_tx_irq(dev, 0);
        if (p->tx_wait != 0u && used <= KW_CFG_SERIAL_TX_RING / 2u) {
            p->tx_wait = 0;             /* exactly with the token */
            wake = 1;
        }
    }
    kw_drv_spin_unlock(&p->lock, key);
    if (wake != 0u)
        (void)kw_sem_give(&p->tx_sem);
#else
    kw_uart_tx_irq(dev, 0);             /* without a ring nobody switches it on */
    kw_drv_spin_unlock(&p->lock, key);
#endif
}

/* A pause of a writer that found the FIFO full. Without a ring this is also where a change of the settings keeps it out: a
 * writer that never gets here is slower than the line, and then the transmitter runs empty by itself. So a write into a free
 * FIFO pays nothing for it. When the time is over the mark has no owner any more: it goes, or every full FIFO would cost the
 * same time again. A caller that cannot sleep only polls. Not inlined: it is not on the way of a byte. */
static void __attribute__((noinline)) write_pause(const struct kw_device *dev)
{
#if !TX_RING
    struct kw_serial_port *p = dev->data;
    uint32_t left = CONFIG_TICKS, key;

    while ((*(const volatile uint8_t *)&p->flags & KW_SERIAL_PF_CONFIG) != 0u && kw_drv_can_block()) {
        if (left == 0u) {
            key = kw_drv_spin_lock(&p->lock);
            p->flags &= (uint8_t)~KW_SERIAL_PF_CONFIG;
            kw_drv_spin_unlock(&p->lock, key);
        } else if (kw_thread_sleep(1) != KW_OK) {
            break;
        } else {
            left--;
        }
    }
#else
    (void)dev;
#endif
    kw_drv_udelay(POLL_STEP_US);
}

int kw_serial_write(const struct kw_device *dev, const void *buf, uint32_t len)
{
    struct kw_serial_port *p = dev->data;
    const uint8_t *b = buf;
    uint32_t done = 0, idle = 0, key, want, moved;
    int n = 0;
#if TX_RING
    uint32_t held = 0;                  /* this thread holds tx_lock: it is the one that waits for the ring */
    uint32_t poll = 0;                  /* this caller cannot wait: it empties the ring itself */
    uint32_t ring;
#endif

    if (len > 0x7FFFFFFFu)
        return KW_EINVAL;
    while (done < len) {
        moved = 0;
        want = least(len - done, KW_SERIAL_BURST);
        key = kw_drv_spin_lock(&p->lock);
#if TX_RING
        ring = (p->flags & KW_SERIAL_PF_IRQ) != 0u && p->panic == 0u && poll == 0u;     /* every round: stop, panic */
#endif
        if (!kw_dev_is_ready(dev)) {
            n = KW_ENODEV;
#if TX_RING
        } else if (ring != 0u && (p->flags & KW_SERIAL_PF_CONFIG) != 0u) {
            n = 0;                      /* as if the ring were full: kw_serial_configure() holds tx_lock */
        } else if (ring != 0u) {
            n = (int)kw_ring_put(&p->tx_ring, b + done, want);
            kw_uart_tx_irq(dev, 1);
            if (held != 0u)
                p->tx_wait = n == 0;
        } else if (kw_ring_used(&p->tx_ring) != 0u) {
            moved = tx_pump(dev);       /* older bytes stay in front */
            n = 0;
#endif
        } else {
            n = (int)kw_uart_fifo_fill(dev, b + done, want);
        }
        kw_drv_spin_unlock(&p->lock, key);
        if (n < 0)
            break;
        done += (uint32_t)n;
        if (n != 0 || moved != 0u) {
            idle = 0;
            continue;
        }
#if TX_RING
        if (ring != 0u) {
            if (held != 0u) {
                /* A token, or the end of a second: that one covers a fault output, which leaves the ring full and the
                 * interrupt off. */
                (void)kw_sem_take(&p->tx_sem, KW_MS(1000));
            } else if (!kw_drv_can_block()) {
                poll = 1;
            } else {
                n = kw_drv_mutex_lock(&p->tx_lock);
                if (n != KW_OK)
                    break;
                held = 1;
            }
            continue;
        }
#endif
        if (idle >= POLL_TIMEOUT_US) {
            n = KW_ETIMEOUT;
            break;
        }
        write_pause(dev);
        idle += POLL_STEP_US;
    }
#if TX_RING
    if (held != 0u)
        kw_drv_mutex_unlock(&p->tx_lock);
#endif
    return done != 0u || n >= 0 ? (int)done : n;
}
KW_EXPORT(serial, kw_serial_write);

/* 0, or the first negative result: a write that stops early says why when the rest is written. */
static int write_whole(const struct kw_device *dev, const char *s, uint32_t n)
{
    while (n != 0u) {
        int r = kw_serial_write(dev, s, n);

        if (r <= 0)
            return r < 0 ? r : KW_ETIMEOUT;
        s += r;
        n -= (uint32_t)r;
    }
    return 0;
}

int kw_serial_write_text(const struct kw_device *dev, const char *buf, uint32_t len)
{
    uint32_t i, from = 0;
    int r = 0;

    for (i = 0; i < len && r == 0; i++) {
        if (buf[i] != '\n')
            continue;
        r = write_whole(dev, buf + from, i - from);
        if (r == 0)
            r = write_whole(dev, "\r\n", 2);
        from = i + 1u;
    }
    if (r == 0)
        r = write_whole(dev, buf + from, len - from);
    return r < 0 ? r : (int)len;
}
KW_EXPORT(serial, kw_serial_write_text);

const struct kw_device *kw_console_dev(void)
{
#if defined(KW_DT_CONSOLE)
    return KW_DT_CONSOLE;
#else
    return NULL;
#endif
}
KW_EXPORT(serial, kw_console_dev);

/* One for all ports. The initial value is what kw_mutex_init() makes. */
static kw_drv_mutex_t serial_line = { .waitq = { &serial_line.waitq, &serial_line.waitq } };

int kw_serial_line_lock(void)
{
    return kw_drv_can_block() && kw_drv_mutex_lock(&serial_line) == KW_OK;
}

void kw_serial_line_unlock(int held)
{
    if (held)
        kw_drv_mutex_unlock(&serial_line);
}

/* The lock guards the order of the output only: at worst the next line begins behind a part of this one. */
void kw_fault_end_thread(kw_thread_t *t)
{
    kw_mutex_abandon(&serial_line, t);
}

int kw_serial_write_atomic(const struct kw_device *dev, const void *buf, uint32_t len)
{
    int held = kw_serial_line_lock();
    int n = kw_serial_write(dev, buf, len);

    kw_serial_line_unlock(held);
    return n;
}

uint32_t kw_serial_write_polled(const struct kw_device *dev, const void *buf, uint32_t len)
{
    struct kw_serial_port *p = dev->data;
    const uint8_t *b = buf;
    uint32_t done = 0, idle = 0, key, n;

    while (done < len) {
        key = kw_drv_spin_lock(&p->lock);
        if (!kw_dev_is_ready(dev)) {
            kw_drv_spin_unlock(&p->lock, key);
            break;
        }
        n = kw_uart_fifo_fill(dev, b + done, least(len - done, KW_SERIAL_BURST));
        kw_drv_spin_unlock(&p->lock, key);
        if (n != 0u) {
            done += n;
            idle = 0;
            continue;
        }
        if (idle >= POLL_TIMEOUT_US)
            break;                      /* nothing is ever written into a full FIFO */
        kw_drv_udelay(POLL_STEP_US);
        idle += POLL_STEP_US;
    }
    return done;
}
KW_EXPORT(serial, kw_serial_write_polled);

/* 1 if nothing waits for the line any more, neither in the ring nor in the hardware. Lock held, port ready, KW_SERIAL_PF_IRQ. */
static int tx_empty(const struct kw_device *dev)
{
#if TX_RING
    const struct kw_serial_port *p = dev->data;

    if (kw_ring_used(&p->tx_ring) != 0u) {
        if (p->panic == 0u)
            kw_uart_tx_irq(dev, 1);     /* it is off if a fault output has stopped the ring */
        return 0;
    }
#endif
    return kw_uart_tx_idle(dev);
}

int kw_serial_flush(const struct kw_device *dev, uint32_t timeout_ms)
{
    struct kw_serial_port *p = dev->data;
    uint32_t waited, key;
    int r;

    if (timeout_ms > 60000u)
        return KW_EINVAL;
    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;               /* a port that was never probed has neither flags nor a mutex */
    if ((p->flags & KW_SERIAL_PF_IRQ) == 0u)
        return KW_ENOTSUP;              /* no tx_idle(): "empty" cannot be seen */
#if TX_RING
    r = kw_drv_mutex_lock(&p->tx_lock);
    if (r != KW_OK)
        return r;
#endif
    for (waited = 0; ; waited += FLUSH_STEP_MS) {
        key = kw_drv_spin_lock(&p->lock);
        if (!kw_dev_is_ready(dev))
            r = KW_ENODEV;
        else
            r = tx_empty(dev) ? KW_OK : KW_EAGAIN;
        kw_drv_spin_unlock(&p->lock, key);
        if (r != KW_EAGAIN)
            break;
        if (waited >= timeout_ms) {
            r = KW_ETIMEOUT;
            break;
        }
        r = kw_thread_sleep(KW_MS(FLUSH_STEP_MS));
        if (r != KW_OK)
            break;
    }
#if TX_RING
    kw_drv_mutex_unlock(&p->tx_lock);
#endif
    return r;
}
KW_EXPORT(serial, kw_serial_flush);

/* ---- settings and counters ------------------------------------------------------------------------ */
int kw_serial_configure(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    struct kw_serial_port *p = dev->data;
    uint32_t waited, key;
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;               /* a port that was never probed has neither flags nor a mutex */
#if TX_RING
    r = kw_drv_mutex_lock(&p->tx_lock);
    if (r != KW_OK)
        return r;
#endif
    /* configure() empties the FIFOs, so "nothing is left to send" is asked in the same hold of the lock. Meanwhile the writes
     * of other threads are kept out: one that writes all the time would never let the transmitter run empty. */
    for (waited = 0; ; waited += FLUSH_STEP_MS) {
        key = kw_drv_spin_lock(&p->lock);
        p->flags &= (uint8_t)~KW_SERIAL_PF_CONFIG;
        if (!kw_dev_is_ready(dev)) {
            r = KW_ENODEV;
        } else if ((p->flags & KW_SERIAL_PF_IRQ) != 0u && waited < CONFIG_WAIT_MS && !tx_empty(dev)) {
            p->flags |= KW_SERIAL_PF_CONFIG;
            r = KW_EAGAIN;
        } else {
            r = kw_uart_configure(dev, cfg);
            if (r == KW_OK)
                p->cfg = *cfg;
        }
        kw_drv_spin_unlock(&p->lock, key);
        if (r != KW_EAGAIN)
            break;
        if (kw_thread_sleep(KW_MS(FLUSH_STEP_MS)) != KW_OK)
            kw_drv_udelay(1000u * FLUSH_STEP_MS);       /* boot */
    }
#if TX_RING
    kw_drv_mutex_unlock(&p->tx_lock);
#endif
    return r;
}
KW_EXPORT(serial, kw_serial_configure);

int kw_serial_get_config(const struct kw_device *dev, struct kw_uart_config *cfg)
{
    struct kw_serial_port *p = dev->data;
    uint32_t key = kw_drv_spin_lock(&p->lock);
    int r = KW_ENODEV;

    if (kw_dev_is_ready(dev)) {
        *cfg = p->cfg;
        r = KW_OK;
    }
    kw_drv_spin_unlock(&p->lock, key);
    return r;
}
KW_EXPORT(serial, kw_serial_get_config);

int kw_serial_get_stats(const struct kw_device *dev, struct kw_uart_stats *st)
{
    struct kw_serial_port *p = dev->data;
    uint32_t key = kw_drv_spin_lock(&p->lock);
    int r = KW_ENODEV;

    if (kw_dev_is_ready(dev)) {
        *st = (struct kw_uart_stats){ p->rx_overruns, p->rx_dropped, p->rx_errors, 0 };
        r = KW_OK;
    }
    kw_drv_spin_unlock(&p->lock, key);
    return r;
}
KW_EXPORT(serial, kw_serial_get_stats);

/* ---- for the drivers ------------------------------------------------------------------------------ */
int kw_serial_port_init(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    struct kw_serial_port *p = dev->data;
    const struct kw_serial_ops *ops = KW_API(dev, struct kw_serial_ops);
    uint32_t key;

    /* Where a loadable driver is replaced, threads may still wait for the semaphores and the mutex: they are made once,
     * everything else is set again. */
#if TX_RING
    if (kw_drv_class_part(dev, sizeof *p, &p->tx_lock)) {
        kw_sem_init(&p->tx_sem, 0, 1);
#else
    if (kw_drv_class_part(dev, sizeof *p, NULL)) {
#endif
#if RX_RING
        kw_sem_init(&p->rx_sem, 0, 1);
#endif
    }
    key = kw_drv_spin_lock(&p->lock);
    p->rx_cb = NULL;
    p->rx_arg = NULL;
    p->rx_overruns = p->rx_dropped = p->rx_errors = 0;
    p->flags = ops->rx_irq != NULL && ops->tx_irq != NULL && ops->tx_idle != NULL ? KW_SERIAL_PF_IRQ : 0u;
    p->panic = 0;
    p->tx_wait = 0;
#if RX_RING
    (void)kw_ring_init(&p->rx_ring, p->rx_buf, sizeof p->rx_buf);
#endif
#if TX_RING
    (void)kw_ring_init(&p->tx_ring, p->tx_buf, sizeof p->tx_buf);
#endif
    p->cfg = *cfg;
    kw_drv_spin_unlock(&p->lock, key);
    return kw_serial_port_resume(dev);
}

int kw_serial_port_resume(const struct kw_device *dev)
{
    struct kw_serial_port *p = dev->data;
    uint32_t key = kw_drv_spin_lock(&p->lock);
    int r = kw_uart_configure(dev, &p->cfg);            /* the settings in force, not those of the devicetree */

    if (r == KW_OK) {
        rx_irq_update(dev);
#if TX_RING
        if ((p->flags & KW_SERIAL_PF_IRQ) != 0u && kw_ring_used(&p->tx_ring) != 0u)
            kw_uart_tx_irq(dev, 1);
#endif
    }
    kw_drv_spin_unlock(&p->lock, key);
    return r;
}

void kw_serial_port_stop(const struct kw_device *dev)
{
    struct kw_serial_port *p = dev->data;
    uint32_t key = kw_drv_spin_lock(&p->lock);          /* waits for an access that is in progress */

    if ((p->flags & KW_SERIAL_PF_IRQ) != 0u) {
        kw_uart_rx_irq(dev, 0);
        kw_uart_tx_irq(dev, 0);
    }
    kw_drv_spin_unlock(&p->lock, key);                  /* everybody who comes later sees "not ready" */
    kw_core_lines_off(dev);     /* a handler on another core may be anywhere in front of the lock: the driver switches the
                                 * clock off next */
#if RX_RING
    (void)kw_sem_give(&p->rx_sem);                      /* a reader that leaves hands the token on */
#endif
#if TX_RING
    (void)kw_sem_give(&p->tx_sem);
    if (kw_drv_mutex_lock(&p->tx_lock) == KW_OK)        /* the writer that waited has left */
        kw_drv_mutex_unlock(&p->tx_lock);
#endif
}

#if KW_CFG_MODULES
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t i, n = 0;

    for (i = 0; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        struct kw_serial_port *p = dev->data;
        uintptr_t cb, arg;
        uint32_t key;

        if (kw_dev_class[i] != KW_CLASS_SERIAL)
            continue;
        key = kw_drv_spin_lock(&p->lock);
        cb = (uintptr_t)p->rx_cb;
        arg = (uintptr_t)p->rx_arg;
        kw_drv_spin_unlock(&p->lock, key);
        if (cb == 0u || !((cb >= lo && cb < hi) || (arg >= lo && arg < hi)))
            continue;
        n++;
        (void)rx_cb_change(dev, NULL, NULL, 1);
    }
    return n;
}
#endif

/* ---- for modules ---------------------------------------------------------------------------------- */
KW_EXPORT_HEADER(serial, "kw/drivers/serial.h");
KW_EXPORT_RULE(serial, "const " KW_EXPORT_CODES
               " KW_CFG_TICK_HZ KW_NO_WAIT KW_FOREVER KW_UART_PARITY_NONE KW_UART_PARITY_ODD KW_UART_PARITY_EVEN "
               "KW_UART_FLOW_NONE KW_UART_FLOW_RTSCTS KW_UART_RX_FRAME KW_UART_RX_PARITY KW_UART_RX_BREAK "
               "KW_UART_RX_OVERRUN");     /* a time of kw_serial_read() is in ticks */

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers the table and the class part, which a driver compiles in. */
int kw_serial_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(serial_drv, "kw/drivers/serial.h");
KW_EXPORT_RULE(serial_drv, "const " KW_EXPORT_CODES
               " KW_UART_PARITY_NONE KW_UART_PARITY_ODD KW_UART_PARITY_EVEN KW_UART_FLOW_NONE KW_UART_FLOW_RTSCTS "
               "KW_UART_RX_FRAME KW_UART_RX_PARITY KW_UART_RX_BREAK KW_UART_RX_OVERRUN KW_SERIAL_BURST KW_SERIAL_PF_IRQ "
               "KW_SERIAL_PF_IN_CB KW_SERIAL_PF_OLD_CB KW_SERIAL_PF_CONFIG");
KW_EXPORT_ATTR(serial_drv, kw_serial_driver_register, kw_serial_driver_register, "uses=kw_driver,kw_serial_ops,kw_serial_port");
KW_EXPORT(serial_drv, kw_serial_port_init);
KW_EXPORT(serial_drv, kw_serial_port_resume);
KW_EXPORT(serial_drv, kw_serial_port_stop);
KW_EXPORT(serial_drv, kw_serial_rx_service);
KW_EXPORT(serial_drv, kw_serial_tx_service);
KW_EXPORT(serial_drv, kw_serial_tx_start);
KW_EXPORT(serial_drv, kw_serial_rx_start);
#endif
