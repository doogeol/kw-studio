/* Class "i2c" (KW_CLASS_I2C): I2C buses. The system is the controller (master) of the bus; with KW_CFG_I2C_TARGET it is a
 * target (slave) on it as well, under one or several addresses of its own. A target is served in the interrupt handler;
 * kw/drivers/i2c_map.h builds commands with sub-address, length, parameters and data on top of it.
 *
 * A device on a bus is a pair { bus, 7-bit address } from its node in the devicetree. Every call takes the lock of the
 * bus once and tests under it that the controller is ready; kw_i2c_lock() keeps the bus for a sequence of transfers.
 *
 * Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the calling core
 * schedules, "any" also an interrupt handler. A call from another context than its comment names returns KW_EISR where it
 * would have to wait. */
#ifndef KW_DRIVERS_I2C_H
#define KW_DRIVERS_I2C_H

#include <stddef.h>
#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_os.h>

/* One message of a transfer: 8 bytes. A transfer is START, message 0, repeated START, message 1, ..., STOP; every message
 * begins with the address byte. */
struct kw_i2c_msg {
    uint8_t *buf;                   /* data to send, or room for the data to receive; NULL only with len 0 */
    uint16_t len;                   /* bytes; 0 = address only (needs KW_I2C_CAP_ZERO_LEN) */
    uint8_t  flags;                 /* KW_I2C_M_* */
    uint8_t  reserved;              /* 0 */
};
#define KW_I2C_M_WRITE 0x00u        /* controller -> target */
#define KW_I2C_M_READ  0x01u        /* target -> controller; the controller answers the last byte with NACK */

/* What a controller can do: its driver tells the class in kw_i2c_bus_init(). */
#define KW_I2C_CAP_ZERO_LEN 0x01u   /* messages of length 0 */
#define KW_I2C_CAP_RECOVER  0x02u   /* has the operation recover */

/* ---- the system as target: events ------------------------------------------------------------------------ */
/* Values and types stand here with every KW_CFG_I2C_TARGET: the keys of the class are then the same with and without it. */

/* What another controller does with one of our addresses is an EXCHANGE: from its START to STOP, to a repeated START or to an
 * error. The handler of the address is told about it in blocks of bytes; a byte is a block of 1. The handler says with every
 * answer how many bytes the next event covers, and inside a block nobody calls it. */
#define KW_I2C_TEV_START 0u         /* own address seen: x->addr, x->flags. Write: may set x->buf and x->len, the room of the
                                     * first block (preset: 1 byte). Read: may give the first block at once (preset: none, and
                                     * a TX event follows) */
#define KW_I2C_TEV_RX    1u         /* the block x->buf[0 .. x->len) is full. The result answers its last byte; the block is
                                     * used again for the next bytes unless the handler sets another */
#define KW_I2C_TEV_TX    2u         /* more is wanted: set x->buf and x->len (1 or more) */
#define KW_I2C_TEV_END   3u         /* the exchange is over: x->status is KW_I2C_END_STOP, KW_I2C_END_RESTART, KW_EIO (bus
                                     * error, overrun, reset of the controller) or KW_ETIMEOUT (a hold took too long).
                                     * x->count: its data bytes. x->len: write: bytes in x->buf since the last RX event;
                                     * read: bytes of the last block that went out. The result is ignored */
/* Results of a handler. */
#define KW_I2C_T_ACK   0            /* START, RX: acknowledge. TX: the data is in x->buf, x->len */
#define KW_I2C_T_HOLD  1            /* hold the clock line until kw_i2c_target_reply(x->bus, x->token, ...). A controller
                                     * without KW_I2C_TCAP_HOLD refuses instead, and that is counted */
#define KW_I2C_T_NACK  (-1)         /* or any other negative value. START: the address is refused and no further event comes
                                     * (without KW_I2C_TCAP_ADDR_NACK: every byte is refused, 0xFF is sent). RX: this byte is
                                     * refused (without KW_I2C_TCAP_BYTE_NACK: the next one). TX: 0xFF is sent to the end */
/* x->flags */
#define KW_I2C_TF_READ    0x01u     /* the other controller reads */
#define KW_I2C_TF_RESTART 0x02u     /* the START was a repeated one: no STOP since the exchange before */
#define KW_I2C_TF_GENCALL 0x04u     /* general call: address 0 */
/* x->status of an exchange without error */
#define KW_I2C_END_STOP    0
#define KW_I2C_END_RESTART 1        /* ended by a repeated START, whoever it addresses */

/* The exchange of a controller: 24 bytes. For the handler only inside its call. buf and len always describe the block that
 * the next RX or TX event reports. A buffer has to live until END, or until the target is unregistered or cut. */
struct kw_i2c_txn {
    uint8_t *buf;                   /* the block; for a read it is only read through */
    uint16_t len;                   /* its bytes */
    uint16_t pos;                   /* those that are done. Class and driver */
    uint16_t count;                 /* data bytes of the exchange reported so far, modulo 65536 */
    uint8_t  addr;                  /* the address that matched */
    uint8_t  flags;                 /* KW_I2C_TF_* */
    uint32_t token;                 /* names a hold that begins with this call; never 0 */
    const struct kw_device *bus;
    int8_t   status;                /* END */
    uint8_t  slot, st, one;         /* class */
};
/* Handler of an own address. arg: that of struct kw_i2c_target; event: KW_I2C_TEV_*; x: the exchange. Returns KW_I2C_T_*.
 *
 * Every START that it answers with KW_I2C_T_ACK or KW_I2C_T_HOLD is followed by exactly one END, before the next START.
 *
 * It runs in the interrupt handler of the controller (or in a thread that polls the controller, before the kernel runs), with
 * interrupts masked and bus.irq_lock held, and the clock of the bus stands still meanwhile: keep it short. It may call what
 * kw/kw.h marks "any context" or "interrupt with KW_NO_WAIT", read and write registers, and call other devices where they
 * allow any context. It calls no kw_i2c_*() function of the same controller and nothing that waits. */
typedef int (*kw_i2c_target_fn)(void *arg, uint32_t event, struct kw_i2c_txn *x);

/* One own address: 16 bytes; may be const. It has to live, unchanged, until it is unregistered. */
struct kw_i2c_target {
    kw_i2c_target_fn fn;
    void    *arg;
    uint16_t addr;                  /* 7 bits */
    uint16_t mask;                  /* address bits that are not compared (KW_I2C_TCAP_MASK); 0: exactly addr */
    uint16_t hold_ms;               /* limit of one hold in milliseconds; 0: KW_CFG_I2C_TARGET_HOLD_MS */
    uint16_t flags;                 /* KW_I2C_TGT_* */
};
#define KW_I2C_TGT_GENCALL 0x01u    /* answer to a general call (a write to address 0), too: KW_I2C_TCAP_GENCALL */
#define KW_I2C_TGT_WAKE    0x02u    /* the controller may be suspended all the same, and then its address wakes the system:
                                     * KW_I2C_TCAP_WAKE. The clock is held until kw_pm_resume() has resumed the controller */

/* Counters of a controller, each modulo 65536. */
struct kw_i2c_tstat {
    uint16_t fill;                  /* bytes 0xFF sent because there was no data */
    uint16_t refused;               /* START refused by the handler; holds that the controller cannot do */
    uint16_t hold_timeout;          /* holds that took too long */
    uint16_t errors;                /* exchanges that ended with an error of the bus */
};

/* What a controller can do in the target role: its driver tells the class in kw_i2c_target_init(). */
#define KW_I2C_TCAP_HOLD      0x01u /* hold the clock as long as the driver wants */
#define KW_I2C_TCAP_ADDR_NACK 0x02u /* refuse an address after the handler has seen it */
#define KW_I2C_TCAP_BYTE_NACK 0x04u /* refuse a byte after the handler has seen it */
#define KW_I2C_TCAP_MASK      0x08u /* address bits that are not compared */
#define KW_I2C_TCAP_GENCALL   0x10u /* answer to a general call */
#define KW_I2C_TCAP_WAKE      0x20u /* see its address while the controller is suspended */
#define KW_I2C_TCAP_SENT      0x40u /* tell that the byte fetched last was not sent. Without: x->count of a read is an upper
                                     * bound */

/* Operations of a controller driver. The mandatory ones come first: "mandatory-ops": 2 in classes.json. */
struct kw_i2c_ops {
    /* Mandatory. The class calls them with the bus lock held, the controller ready and the arguments checked. */

    /* Runs the whole transfer for the 7-bit address addr. Each message may take kw_i2c_msg_timeout_us() at most. KW_OK:
     * all messages are done; KW_ENODEV: address not acknowledged; KW_EIO: data byte not acknowledged; KW_EAGAIN:
     * arbitration lost; KW_EBUSY: bus not free before START; KW_ETIMEOUT. After any result but KW_EAGAIN the controller
     * has sent STOP. If it could not, because the clock line is held, it has released the lines, and the next transfers
     * return KW_EBUSY until its STOP went out (it tries first thing in every transfer) or recover() has freed the bus.
     * Thread or boot. */
    int (*xfer)(const struct kw_device *dev, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num);
    /* Programs the bus speed: the highest rate of SCL that the IP can make and that is not above hz. KW_OK; KW_EINVAL:
     * hz is below what the IP can do. Thread or boot. */
    int (*set_speed)(const struct kw_device *dev, uint32_t hz);

    /* Optional. */

    /* Frees a bus that a target holds (SDA low): up to 9 clock pulses, then STOP. KW_OK: the bus is free; KW_ETIMEOUT: it
     * is still held. Thread or boot. */
    int (*recover)(const struct kw_device *dev);
#if KW_CFG_I2C_TARGET
    /* The target role: both, or neither.
     * target_set: t != NULL: own address number `slot` answers to t->addr with t->mask and t->flags, whatever it was before.
     * NULL: it answers no more: after the return no START is reported for it. An exchange that is in progress goes on: the
     * class refuses the rest of it. The device may be suspended. KW_OK, or < 0 and nothing has changed. Thread. */
    int (*target_set)(const struct kw_device *dev, uint32_t slot, const struct kw_i2c_target *t);
    /* Goes on where a KW_I2C_T_HOLD or KW_I2C_TX_HOLD has stopped: answers the address or the byte with `verdict`
     * (KW_I2C_T_ACK or KW_I2C_T_NACK), or fetches the byte that was wanted with kw_i2c_target_tx(). bus.irq_lock held. */
    void (*target_resume)(const struct kw_device *dev, int verdict);
#endif
};

/* Class part of a bus: the FIRST member of struct <driver>_data of every I2C controller driver. 48 bytes, with
 * KW_CFG_I2C_TARGET 136 (48 of them a timer) and 4 for every own address. */
struct kw_i2c_bus {
    kw_drv_mutex_t lock;            /* one transfer at a time (recursive) */
    uint32_t hz;                    /* speed in force, as it was asked for */
    uint16_t timeout_ms;            /* allowance per message beyond its own bit times; first KW_CFG_I2C_TIMEOUT_MS */
    uint16_t byte_us;               /* 9 bit times in microseconds, rounded up: at most 64286 */
    uint16_t max_len;               /* longest message of the controller; 0 = 65535 */
    uint8_t  max_msgs;              /* most messages per transfer; 0 = no limit */
    uint8_t  caps;                  /* KW_I2C_CAP_* */
    /* For the driver: what its handler shares with threads. The class takes it for the target role, and holds it when it
     * calls the handler of a target. */
    kw_drv_spin_t irq_lock;
#if KW_CFG_I2C_TARGET
    uint8_t  tcaps, tslots;         /* KW_I2C_TCAP_*; own addresses, 0: no target role */
    uint8_t  held_ev, nreg;         /* event that is held; own addresses in use (bus lock) */
    const struct kw_i2c_target *tgt[KW_CFG_I2C_TARGET_SLOTS];
    struct kw_i2c_txn t;            /* the exchange */
    struct kw_i2c_tstat tstat;
    uint32_t hold_end;              /* low half of the tick at which the hold is over */
    kw_timer_t hold;
#endif
};
#define KW_I2C_MIN_HZ 140u          /* below it the time limit of the longest message does not fit 32 bits: refused */

/* ---- what a controller driver calls ------------------------------------------------------------------ */
/* Returns the time limit of one message of len bytes in microseconds: timeout_ms + (len + 1) x 9 bit times, which fits 32
 * bits for every message. Any context. */
static inline uint32_t kw_i2c_msg_timeout_us(const struct kw_i2c_bus *b, uint32_t len)
{
    return (uint32_t)b->timeout_ms * 1000u + (len + 1u) * b->byte_us;
}
/* Fills the class part and programs the speed hz with set_speed() of the driver. For probe(), once; resume() programs
 * bus.hz again by itself. caps: KW_I2C_CAP_*; max_len, max_msgs: limits of the controller per message (at most 65535) and
 * per transfer (at most 255), 0 = none. KW_OK; KW_EINVAL: hz is below KW_I2C_MIN_HZ; else the error of set_speed(). Boot
 * or thread. */
int  kw_i2c_bus_init(const struct kw_device *dev, uint32_t hz, uint32_t caps, uint32_t max_len, uint32_t max_msgs);
/* For suspend() and remove(): waits for the transfer that is running and keeps others out until kw_i2c_bus_unlock(). KW_OK;
 * KW_EISR: not locked. The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_i2c_bus_lock(const struct kw_device *dev);
/* Releases what kw_i2c_bus_lock() took. Thread. */
void kw_i2c_bus_unlock(const struct kw_device *dev);
#if KW_CFG_I2C_TARGET
/* ---- what a controller driver calls for the target role -------------------------------------------------- */
/* Says what the controller can do: tcaps: KW_I2C_TCAP_*; slots: own addresses, of which the class uses
 * KW_CFG_I2C_TARGET_SLOTS at most. In probe(), behind kw_i2c_bus_init(); a driver without the target role does not call it.
 * Boot or thread. */
void kw_i2c_target_init(const struct kw_device *dev, uint32_t tcaps, uint32_t slots);
/* The four calls of the interrupt handler, all with bus.irq_lock held:
 *
 *   start    own address `slot` was seen. addr: what stood on the bus; flags: KW_I2C_TF_*
 *   rx       a byte has arrived
 *   tx       a byte is wanted. Returns it, or KW_I2C_TX_HOLD
 *   end      STOP, repeated START, error or reset of the engine: once per start, before the next one. status:
 *            KW_I2C_END_STOP, KW_I2C_END_RESTART or KW_EIO; unsent: bytes that were fetched with tx and did not go out
 *
 * start and rx return KW_I2C_T_ACK, KW_I2C_T_NACK or KW_I2C_T_HOLD. After a hold the driver keeps the clock low, switches the
 * interrupt of the cause off and goes on in target_resume(). When one interrupt brings an end and the next address, the end
 * comes first. A FIFO or a DMA may move bytes straight from and to t.buf + t.pos of the class part, up to t.len, and advance
 * t.pos; the last byte of a written block goes through rx. A driver fetches at most one byte beyond the present block ahead of
 * the wire: tx reports a block as sent when it asks for the next one, and unsent takes back bytes of the present block only. */
int  kw_i2c_target_start(const struct kw_device *dev, uint32_t slot, uint32_t addr, uint32_t flags);
void kw_i2c_target_end(const struct kw_device *dev, int status, uint32_t unsent);
#define KW_I2C_TX_HOLD 0x100        /* no byte yet: hold the clock */
/* The ends of a block, for the two functions below. */
int  kw_i2c_target_rx_block(const struct kw_device *dev, uint32_t byte);
int  kw_i2c_target_tx_block(const struct kw_device *dev);
static inline __attribute__((always_inline)) int kw_i2c_target_rx(const struct kw_device *dev, uint32_t byte)
{
    struct kw_i2c_txn *x = &((struct kw_i2c_bus *)dev->data)->t;
    uint32_t pos = x->pos;

    if (pos + 1u < x->len) {
        x->buf[pos] = (uint8_t)byte;
        x->pos = (uint16_t)(pos + 1u);
        return KW_I2C_T_ACK;
    }
    return kw_i2c_target_rx_block(dev, byte);
}
static inline __attribute__((always_inline)) int kw_i2c_target_tx(const struct kw_device *dev)
{
    struct kw_i2c_txn *x = &((struct kw_i2c_bus *)dev->data)->t;
    uint32_t pos = x->pos;

    if (pos < x->len) {
        x->pos = (uint16_t)(pos + 1u);
        return x->buf[pos];
    }
    return kw_i2c_target_tx_block(dev);
}
/* kw_i2c_txn.st: the state of an exchange, for the class core. */
#define KW_I2C_TST_IDLE 0u          /* no exchange */
#define KW_I2C_TST_OPEN 1u
#define KW_I2C_TST_MUTE 2u          /* the handler gives no more data; its END is still to come */
#define KW_I2C_TST_DEAD 3u          /* refused, or over for the handler: the rest is refused and nobody is called */
#define KW_I2C_TST_HELD 0x80u       /* besides OPEN: the clock is held */
/* 1 while another controller has an exchange with a target of ours whose END is still to come, else 0. Any context. */
static inline int kw_i2c_target_active(const struct kw_i2c_bus *b)
{
    uint32_t st = b->t.st & ~KW_I2C_TST_HELD;

    return st == KW_I2C_TST_OPEN || st == KW_I2C_TST_MUTE;
}
/* For suspend(), asked under kw_i2c_bus_lock() with bus.irq_lock held: 0: no target is registered: switch the controller off.
 * 1: every target has KW_I2C_TGT_WAKE and no exchange is open: suspend, but leave the comparison of the address on.
 * KW_EBUSY: suspend() returns it. Thread. */
int  kw_i2c_target_suspend(const struct kw_device *dev);
#endif
#if KW_CFG_DRIVER_MODULES
/* What a loadable I2C controller driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_i2c_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* ---- controller calls of the class core ---------------------------------------------------------------- */
/* The operations above through the table of the device, for i2c_core.c and for a probe() of the controller: the bus lock is
 * held and the arguments are checked. An optional operation that the driver lacks is KW_ENOTSUP. */
#ifndef KW_MODULE_BUILD
/* xfer() of the driver. Thread or boot. */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_xfer(const struct kw_device *dev, uint16_t addr,
                                                                  const struct kw_i2c_msg *msgs, uint32_t num)
{
    return KW_API(dev, struct kw_i2c_ops)->xfer(dev, addr, msgs, num);
}
/* set_speed() of the driver. Thread or boot. */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_set_speed(const struct kw_device *dev, uint32_t hz)
{
    return KW_API(dev, struct kw_i2c_ops)->set_speed(dev, hz);
}
/* recover() of the driver, or KW_ENOTSUP. Thread or boot. */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_recover(const struct kw_device *dev)
{
    const struct kw_i2c_ops *ops = KW_API(dev, struct kw_i2c_ops);

    return ops->recover != NULL ? ops->recover(dev) : KW_ENOTSUP;
}
#if KW_CFG_I2C_TARGET
/* target_set() of the driver: kw_i2c_target_init() was called, so it is there. Thread. */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_target_set(const struct kw_device *dev, uint32_t slot,
                                                                        const struct kw_i2c_target *t)
{
    return KW_API(dev, struct kw_i2c_ops)->target_set(dev, slot, t);
}
/* target_resume() of the driver, for a hold that is on. bus.irq_lock held. */
static inline __attribute__((always_inline)) void kw_i2c_ctlr_target_resume(const struct kw_device *dev, int verdict)
{
    KW_API(dev, struct kw_i2c_ops)->target_resume(dev, verdict);
}
#endif
#endif

/* ---- the system as controller ------------------------------------------------------------------------- */
/* Runs a transfer of num messages (1 or more) with the 7-bit address addr (0 to 0x7F). Never repeats one by itself. KW_OK;
 *   KW_EINVAL    addr above 0x7F, no message, a message with a length and no buffer
 *   KW_ENOTSUP   a message of length 0, too long, or too many of them for this controller
 *   KW_ENODEV    nobody has acknowledged the address, or the controller is not ready
 *   KW_EIO       a data byte was not acknowledged; the bytes before it have arrived
 *   KW_EAGAIN    another controller has won the bus: the caller may try again
 *   KW_EBUSY     the bus is not free (also: another controller talks to a target of ours), or a STOP is still owed because
 *                the clock line was held: kw_i2c_recover()
 *   KW_ETIMEOUT  the hardware did not finish in time (clock line held low)
 *   KW_EISR      the caller may not block
 * Thread or boot. */
int kw_i2c_transfer(const struct kw_device *bus, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num);
/* Sends one message: len bytes (at most 65535) of buf to addr. Results as kw_i2c_transfer(); KW_EINVAL also for a larger
 * len. Thread or boot. */
int kw_i2c_write(const struct kw_device *bus, uint16_t addr, const void *buf, uint32_t len);
/* Receives one message: len bytes (at most 65535) from addr into buf. Results and contexts as kw_i2c_write(). */
int kw_i2c_read(const struct kw_device *bus, uint16_t addr, void *buf, uint32_t len);
/* Sends wlen bytes of wbuf and, after a repeated START, receives rlen bytes into rbuf: the pattern "register number, then
 * data". Results and contexts as kw_i2c_write(). */
int kw_i2c_write_read(const struct kw_device *bus, uint16_t addr, const void *wbuf, uint32_t wlen,
                      void *rbuf, uint32_t rlen);
/* Changes the speed of the bus, in Hz, for all devices on it. KW_OK; KW_EINVAL: below KW_I2C_MIN_HZ or below what the
 * controller can make, and the speed stays; KW_ENODEV; KW_EISR. Thread. */
int kw_i2c_set_speed(const struct kw_device *bus, uint32_t hz);
/* Changes the time that a message may take beyond its own bit times: 1 to 60000 milliseconds. KW_OK; KW_EINVAL; KW_ENODEV;
 * KW_EISR. Thread. */
int kw_i2c_set_timeout(const struct kw_device *bus, uint32_t ms);
/* Frees a bus whose data line a target holds low, by clocking the target. KW_OK: the bus is free; KW_ETIMEOUT: it is still
 * held; KW_ENOTSUP: this controller cannot; KW_ENODEV; KW_EISR. Thread. */
int kw_i2c_recover(const struct kw_device *bus);
/* Keeps the bus for a sequence of transfers of this thread: nobody else transfers until kw_i2c_unlock(). Calls may be
 * nested. KW_OK; KW_ENODEV or KW_EISR: not locked. The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_i2c_lock(const struct kw_device *bus);
/* Releases what kw_i2c_lock() took: once per successful call. Thread. */
void kw_i2c_unlock(const struct kw_device *bus);

#if KW_CFG_I2C_TARGET
/* ---- the system as target ------------------------------------------------------------------------------- */
/* The target role does not take the lock of the bus. While another controller talks to one of our addresses, transfers of our
 * own return KW_EBUSY; one that loses the bus to a START for our address returns KW_EAGAIN. So a thread that answers a hold
 * must not need the same bus as controller. */

/* Begins to answer to t->addr with t->fn(t->arg, ...). As long as a target is registered the controller keeps its driver, and
 * it is suspended only as KW_I2C_TGT_WAKE says. KW_OK;
 *   KW_EINVAL    no handler, an address or mask above 0x7F, an unknown flag
 *   KW_ENOTSUP   the controller has no target role, or lacks what mask or flags ask for
 *   KW_EBUSY     t is registered, or it and another target would answer to one address
 *   KW_ENOMEM    no own address is free (KW_CFG_I2C_TARGET_SLOTS, or the controller has fewer)
 *   KW_ENODEV, KW_EISR
 * Thread. */
int kw_i2c_target_register(const struct kw_device *bus, const struct kw_i2c_target *t);
/* Stops answering. On return the handler is not running and is never called again, none of its buffers is used any more, and a
 * clock line that was held for it is free; an exchange in progress is refused to its end, without END. KW_OK; KW_ENOENT: t is
 * not registered here; KW_EISR. Thread, never the handler. */
int kw_i2c_target_unregister(const struct kw_device *bus, const struct kw_i2c_target *t);
/* Answers the hold that got `token`: verdict (KW_I2C_T_ACK or negative), buf and len as the handler would have returned and set
 * them; buf NULL: the block stays as it is. KW_OK; KW_ENOENT: that hold is over (answered, timed out, bus error, unregistered)
 * and nothing has changed; KW_EINVAL: verdict is KW_I2C_T_HOLD, or len is above 65535. Any context but a handler of this
 * controller. */
int kw_i2c_target_reply(const struct kw_device *bus, uint32_t token, int verdict, void *buf, uint32_t len);
/* Refuses the rest of the exchange that is in progress on t, as kw_i2c_target_unregister() does; t stays registered. On return
 * no buffer of the exchange is used any more, and no END comes. KW_OK; KW_ENOENT: there is none. Contexts as
 * kw_i2c_target_reply(). */
int kw_i2c_target_cut(const struct kw_device *bus, const struct kw_i2c_target *t);
/* Copies the counters of the controller to *out. KW_OK; KW_ENODEV: it never had a driver. Contexts as kw_i2c_target_reply(). */
int kw_i2c_target_get_stats(const struct kw_device *bus, struct kw_i2c_tstat *out);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, called by kw_dev_cb_purge(): unregisters every target whose object, handler or argument lies in
 * [lo, hi), as kw_i2c_target_unregister() does. Returns their number. Thread. */
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
#endif
#endif

#endif /* KW_DRIVERS_I2C_H */
