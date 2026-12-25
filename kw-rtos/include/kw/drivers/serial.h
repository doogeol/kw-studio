/* Class "serial" (KW_CLASS_SERIAL): asynchronous serial ports (UARTs).
 *
 * Consumers call kw_serial_*(). The class core, drivers/serial/serial_core.c, holds the lock of the port, the optional
 * receive and transmit rings and the receive callback; a driver only moves bytes between a buffer and its FIFOs.
 *
 * Rings: KW_CFG_SERIAL_RX_RING and KW_CFG_SERIAL_TX_RING bytes in every port, 0 = none. Nobody starts or stops a port:
 * with a receive ring it receives from its probe on, without one into its hardware FIFO, and with a receive callback the
 * bytes go there. A byte is delivered to exactly one reader; which one, when two threads read one port, is not defined.
 *
 * Contexts in the comments are those of kw/device.h. The console (kw/console.h) and the stream of a shell
 * (kw/serial_shell.h) are made of these calls. */
#ifndef KW_DRIVERS_SERIAL_H
#define KW_DRIVERS_SERIAL_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/kw.h>
#include <kw/linker.h>

#if KW_CFG_DRIVER_MODEL

/* ---- line settings -------------------------------------------------------------------------------- */
/* Settings of the line: 8 bytes, no padding. */
struct kw_uart_config {
    uint32_t baud;                  /* bits per second */
    uint8_t  data_bits;             /* 5 to 8; every driver supports 8 */
    uint8_t  parity;                /* KW_UART_PARITY_* */
    uint8_t  stop_bits;             /* 1 or 2 */
    uint8_t  flow;                  /* KW_UART_FLOW_* */
};
#define KW_UART_PARITY_NONE 0u
#define KW_UART_PARITY_ODD  1u
#define KW_UART_PARITY_EVEN 2u
#define KW_UART_FLOW_NONE   0u
#define KW_UART_FLOW_RTSCTS 1u      /* the hardware stops the transmitter while the other side does not want bytes */

/* Receive status of one byte: *status of fifo_read(), last argument of the receive callback. */
#define KW_UART_RX_FRAME    0x01u   /* framing error */
#define KW_UART_RX_PARITY   0x02u   /* parity error */
#define KW_UART_RX_BREAK    0x04u   /* break condition (the byte is 0) */
#define KW_UART_RX_OVERRUN  0x08u   /* at least one byte before this one was lost in the hardware */

/* Error counters of a port since its probe, never cleared: 8 bytes. They stop at 65535. */
struct kw_uart_stats {
    uint16_t rx_overruns;           /* times the hardware reported lost bytes (KW_UART_RX_OVERRUN) */
    uint16_t rx_dropped;            /* bytes lost because the receive ring was full */
    uint16_t rx_errors;             /* bytes with a framing or parity error, and breaks */
    uint16_t reserved;              /* 0 */
};

/* ---- operations of a serial driver ---------------------------------------------------------------- */
/* The first three are mandatory ("mandatory-ops": 3 in classes.json). The class core calls every operation with the port
 * lock held, so interrupts are masked: none may wait or take a lock. Holding the lock makes a status check and the data
 * access behind it one step, whoever else uses the port. Only the fault output (kw/console.h) calls fifo_fill() and
 * tx_irq() without the lock. */
struct kw_serial_ops {
    /* Puts bytes into the transmit FIFO while it has room. Returns how many (0: no room). */
    uint32_t (*fifo_fill)(const struct kw_device *dev, const uint8_t *buf, uint32_t len);
    /* Takes bytes out of the receive FIFO until it is empty, `len` is reached or a byte came with a KW_UART_RX_* flag: that
     * byte is the last one stored, and *status holds its flags (else 0). Returns how many. */
    uint32_t (*fifo_read)(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status);
    /* Applies line settings. KW_OK; KW_ENOTSUP: a setting that the hardware lacks; KW_EINVAL: baud 0 or not reachable
     * within 3 %. After an error the old settings are still in force. */
    int  (*configure)(const struct kw_device *dev, const struct kw_uart_config *cfg);
    /* Optional, all three or none: hardware without interrupts has none. */
    void (*rx_irq)(const struct kw_device *dev, int on);        /* on != 0: the handler is entered while received bytes wait */
    void (*tx_irq)(const struct kw_device *dev, int on);        /* on != 0: ... while the transmit FIFO has room */
    int  (*tx_idle)(const struct kw_device *dev);               /* 1: transmit FIFO and shift register are empty, else 0 */
};

/* Bytes that move in one hold of the port lock: the length of the stretch with masked interrupts. */
#define KW_SERIAL_BURST 16u

#ifndef KW_MODULE_BUILD
/* Controller calls, for the class core and the fault output only: one jump each, contracts as in the table above. The last
 * three only on a port with KW_SERIAL_PF_IRQ. */
static inline __attribute__((always_inline)) uint32_t kw_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf,
                                                                        uint32_t len)
{
    return KW_API(dev, struct kw_serial_ops)->fifo_fill(dev, buf, len);
}
static inline __attribute__((always_inline)) uint32_t kw_uart_fifo_read(const struct kw_device *dev, uint8_t *buf,
                                                                        uint32_t len, uint32_t *status)
{
    return KW_API(dev, struct kw_serial_ops)->fifo_read(dev, buf, len, status);
}
static inline __attribute__((always_inline)) int kw_uart_configure(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    return KW_API(dev, struct kw_serial_ops)->configure(dev, cfg);
}
static inline __attribute__((always_inline)) void kw_uart_rx_irq(const struct kw_device *dev, int on)
{
    KW_API(dev, struct kw_serial_ops)->rx_irq(dev, on);
}
static inline __attribute__((always_inline)) void kw_uart_tx_irq(const struct kw_device *dev, int on)
{
    KW_API(dev, struct kw_serial_ops)->tx_irq(dev, on);
}
static inline __attribute__((always_inline)) int kw_uart_tx_idle(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_serial_ops)->tx_idle(dev);
}
#endif

/* ---- class part of a port ------------------------------------------------------------------------- */
/* Receive callback: gets every received byte, `status` = KW_UART_RX_* of this byte. Interrupt context, no lock held; all
 * handlers of one priority level share a small stack: store the byte and return. It must not call
 * kw_serial_set_rx_callback(). arg: as given with the function. */
typedef void (*kw_serial_rx_cb_t)(void *arg, uint8_t c, uint32_t status);

/* FIRST member of struct <driver>_data of every serial driver; only the class core writes it. 32 bytes without rings; the
 * receive ring adds 48 bytes + its size, the transmit ring 80 bytes + its size. */
struct kw_serial_port {
    kw_drv_spin_t  lock;            /* everything below except tx_lock and panic, and every access to the hardware */
    kw_serial_rx_cb_t rx_cb;        /* NULL: received bytes go to the ring, or wait in the FIFO for a reader */
    void    *rx_arg;
    struct kw_uart_config cfg;      /* settings in force */
    uint16_t rx_overruns;           /* the counters of struct kw_uart_stats */
    uint16_t rx_dropped;
    uint16_t rx_errors;
    uint8_t  flags;                 /* KW_SERIAL_PF_* */
    uint8_t  panic;                 /* 1 while the fault output owns the transmitter. The fault path stores it without the
                                     * lock, whose holder may be the faulted code; hence a byte of its own */
    uint8_t  tx_wait;               /* a writer waits for room in the transmit ring: set by the holder of tx_lock, cleared
                                     * by whoever gives tx_sem for it */
#if KW_CFG_SERIAL_RX_RING > 0
    kw_sem_t  rx_sem;               /* at most 1 token: "look at the port again" */
    kw_ring_t rx_ring;
    uint8_t   rx_buf[KW_CFG_SERIAL_RX_RING];
#endif
#if KW_CFG_SERIAL_TX_RING > 0
    kw_drv_mutex_t tx_lock;         /* taken by a writer that must wait for the ring, by flush and by configure */
    kw_sem_t  tx_sem;               /* at most 1 token, for the holder of tx_lock */
    kw_ring_t tx_ring;
    uint8_t   tx_buf[KW_CFG_SERIAL_TX_RING];
#endif
};
#define KW_SERIAL_PF_IRQ    0x01u   /* the driver has the three interrupt operations */
#define KW_SERIAL_PF_IN_CB  0x02u   /* the handler is delivering bytes to the receive callback */
#define KW_SERIAL_PF_OLD_CB 0x04u   /* ... to one that has been replaced since: somebody waits for the end of this entry */
#define KW_SERIAL_PF_CONFIG 0x08u   /* kw_serial_configure() waits for the transmitter: writes of threads wait for it */

/* ---- what a serial driver calls ------------------------------------------------------------------- */
/* In probe(), when the block has its clock: prepares the class part, applies `cfg` with configure() and, with a receive
 * ring, switches the receive interrupt on (the line of the device is still off). KW_OK, or the result of configure().
 * Boot or thread. */
int  kw_serial_port_init(const struct kw_device *dev, const struct kw_uart_config *cfg);
/* In resume(), when the block has its clock again: applies the settings that were in force and switches the interrupts on
 * that the port needs. The rings, their contents and the callback are kept. KW_OK, or the result of configure(). Thread. */
int  kw_serial_port_resume(const struct kw_device *dev);
/* The first step of suspend() and remove(): switches both interrupts off and lets every blocked reader and writer return
 * with KW_ENODEV or with what it has moved. When it returns, nothing touches the hardware through the class core any
 * more, and no handler of the device is running: its interrupt lines are off until the driver core switches them on after
 * resume() or probe(), so suspend() must not refuse behind this call. Thread, or boot in remove(); with a transmit ring
 * it may block for a moment. */
void kw_serial_port_stop(const struct kw_device *dev);
/* For the interrupt handler while received bytes wait and the receive interrupt is on: takes up to KW_SERIAL_BURST bytes out
 * of the hardware and hands them to the callback or puts them into the ring. Bytes that are left bring the interrupt again.
 * Interrupt, no lock held. */
void kw_serial_rx_service(const struct kw_device *dev);
/* For the interrupt handler while the transmit FIFO has room and the transmit interrupt is on: moves up to KW_SERIAL_BURST
 * bytes from the ring to the hardware; switches the interrupt off when the ring is empty. Interrupt, no lock held. */
void kw_serial_tx_service(const struct kw_device *dev);
/* For tx_irq(dev, 1) of a driver whose hardware reports that a place in the transmit FIFO has BECOME free, and not that one is
 * free: moves bytes from the ring to the hardware at once, so that there will be such an event. Nothing without a ring.
 * Any context, port lock held. */
void kw_serial_tx_start(const struct kw_device *dev);
/* For rx_irq(dev, 1) of a driver whose hardware reports that a byte HAS ARRIVED, and not that one waits: with a byte waiting
 * already, asks for one run of the interrupt handler, which has to look at the state of the receiver and not only at the
 * requests. While the lines of the device are off it comes when they go on. Without effect on RISC-V (kw_arch_irq_pend()
 * in kw/drv_arch.h). Any context, port lock held. */
void kw_serial_rx_start(const struct kw_device *dev);

/* ---- consumer calls ------------------------------------------------------------------------------- */
/* Reads 1 to `len` bytes: returns as soon as at least one byte is there, with as many as are there. timeout: ticks,
 * KW_NO_WAIT or KW_FOREVER. The ring holds what arrived since the probe or since the last read: who wants new bytes only
 * reads with KW_NO_WAIT until KW_EAGAIN first. Without a ring the call looks into the hardware FIFO once per tick. Bytes
 * with a framing or parity error and breaks are counted and not delivered.
 * Returns the count (>= 1); KW_EAGAIN: nothing there, with KW_NO_WAIT; KW_ETIMEOUT; KW_ENODEV: the port is not ready, or
 * was stopped while the call waited; KW_EISR: it would have to wait where that is not allowed; KW_EINVAL: `len` is 0, or a
 * receive callback is installed, also while the call waits. Thread; boot and interrupt with KW_NO_WAIT. */
int  kw_serial_read(const struct kw_device *dev, void *buf, uint32_t len, uint32_t timeout);
/* Writes `len` bytes (0: returns 0). A write of at most KW_SERIAL_BURST bytes that fits is one piece; longer writes of two
 * threads may mix at borders of 16 bytes: threads whose longer messages must stay whole take a mutex of their own around
 * the call. With a transmit ring a thread blocks while the ring is full; without one, or in a caller that cannot wait
 * (interrupt, boot, interrupts masked), the call spins: it moves the ring into the hardware first, then its own bytes, so
 * nothing is lost and the order holds. A thread also waits, at most 120 ms, while kw_serial_configure() changes the settings.
 * Returns the number of bytes sent or queued: `len`, or fewer when the port was stopped meanwhile or the transmitter took
 * nothing for 20 ms; KW_ENODEV: not ready; KW_ETIMEOUT: not one byte could be sent; KW_EINVAL: `len` above 0x7FFFFFFF.
 * Any context except a fault handler. */
int  kw_serial_write(const struct kw_device *dev, const void *buf, uint32_t len);
/* kw_serial_write() for a line that must stay whole: calls of THIS function by threads never mix with each other, on any
 * port. Bytes of a plain kw_serial_write(), of a handler and of the fault output may still fall in between. A caller that
 * cannot block gets a plain kw_serial_write(). Parameters, results and contexts of that call. Not for modules. */
int  kw_serial_write_atomic(const struct kw_device *dev, const void *buf, uint32_t len);
/* kw_serial_write() of text: every '\n' leaves as CR LF. Returns `len` when all of it is sent or queued, or the first negative
 * result of kw_serial_write(); a part of the text may be out then. Blocking, contexts and mixing are those of
 * kw_serial_write(); no line lock is taken. Formatted text: kw_serial_printf() in kw/fmt.h. */
int  kw_serial_write_text(const struct kw_device *dev, const char *buf, uint32_t len);
#ifndef KW_MODULE_BUILD
/* The mutex of kw_serial_write_atomic(), for a function of the firmware that writes one line in several pieces. lock: 1, it is
 * held; 0: the caller cannot block (handler, boot, interrupts masked) and writes without it. unlock: `held` is that result.
 * In between only writes to serial devices: every thread that prints waits. */
int  kw_serial_line_lock(void);
void kw_serial_line_unlock(int held);
#endif
/* The device of /chosen/stdout-path, or NULL: the board has none. The way of a module to the console, which has no
 * KW_DT_CONSOLE; the same source built into the firmware may use it, too. Any context. */
const struct kw_device *kw_console_dev(void);
/* Sends `len` bytes past the transmit ring and never blocks: spins while the FIFO is full, at most 20 ms without progress.
 * The bytes may fall between those of a thread that writes with kw_serial_write(). Returns the number of bytes sent, 0 to
 * `len`; 0 on a port that is not ready. Any context except a fault handler. */
uint32_t kw_serial_write_polled(const struct kw_device *dev, const void *buf, uint32_t len);
/* Waits until everything written has left the shift register, at most `timeout_ms` milliseconds (up to 60000). KW_OK;
 * KW_ETIMEOUT; KW_ENODEV; KW_EINVAL: timeout_ms; KW_ENOTSUP: hardware without interrupts cannot tell; KW_EISR. Thread. */
int  kw_serial_flush(const struct kw_device *dev, uint32_t timeout_ms);
/* Changes the line settings; waits first, at most 100 ms, until everything written has left the shift register. What another
 * thread writes meanwhile with kw_serial_write() waits for the new settings; without a transmit ring only once the FIFO is
 * full, and what still found room in it leaves with the old ones. Lost are: received bytes that still stand in the hardware
 * FIFO; what the transmit FIFO holds if flow control, a very low baud rate or polled output and handlers without a pause keep
 * it busy for the whole 100 ms. KW_OK; KW_ENOTSUP and KW_EINVAL as configure() of the driver, the old settings are kept;
 * KW_ENODEV; KW_EISR. Thread. */
int  kw_serial_configure(const struct kw_device *dev, const struct kw_uart_config *cfg);
/* Copies the settings in force. KW_OK or KW_ENODEV. Any context. */
int  kw_serial_get_config(const struct kw_device *dev, struct kw_uart_config *cfg);
/* Copies the error counters. KW_OK or KW_ENODEV. Any context. */
int  kw_serial_get_stats(const struct kw_device *dev, struct kw_uart_stats *st);
/* Installs (cb != NULL), replaces or removes (cb == NULL) the receive callback; `arg` is handed to it. While one is
 * installed every received byte goes to it and kw_serial_read() returns KW_EINVAL. When the call returns, the previous
 * callback is not running and will not be called again, and none is ever called with the argument of another one. KW_OK;
 * KW_ENOTSUP: the driver has no interrupt operations; KW_ENODEV: the port is not ready, and nothing has changed: a callback
 * that was installed before a suspend stays, may still be running while the suspend is under way, and is called again after
 * the resume. Thread or boot, never the callback itself. */
int  kw_serial_set_rx_callback(const struct kw_device *dev, kw_serial_rx_cb_t cb, void *arg);
/* Returns the number of bytes waiting in the receive ring; 0 without a ring. Any context. */
uint32_t kw_serial_rx_avail(const struct kw_device *dev);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, behind kw_dev_cb_purge(): removes every receive callback whose function or argument lies in
 * [lo, hi), on suspended ports and on ports that are being suspended, too. When it returns none of them is running. Returns
 * their number. Thread. */
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi);
#endif

#if KW_CFG_DRIVER_MODULES
/* What a loadable serial driver calls instead of kw_driver_register(), whose contract it has. Thread. */
int kw_serial_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_CFG_DRIVER_MODEL */
#endif /* KW_DRIVERS_SERIAL_H */
