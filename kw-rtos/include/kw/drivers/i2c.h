/* Class "i2c" (KW_CLASS_I2C): I2C buses. The system is the controller (master) of the bus; with KW_CFG_I2C_TARGET it can
 * be a target (slave) on it as well.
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
#define KW_I2C_CAP_TARGET   0x04u   /* can act as a target */

/* Events of the target role, with the values that Linux gives them. "*val" is the last argument of the callback. */
#define KW_I2C_TARGET_READ_REQUESTED  0u    /* own address + read: *val = first byte to send. The result is ignored */
#define KW_I2C_TARGET_WRITE_REQUESTED 1u    /* own address + write, no data yet. Return 0, or a negative value: the bytes
                                             * that follow are answered with NACK until STOP */
#define KW_I2C_TARGET_READ_PROCESSED  2u    /* the previous byte is out: *val = next byte. It may never be sent, because
                                             * the controller fetches ahead: keep it until STOP. The result is ignored */
#define KW_I2C_TARGET_WRITE_RECEIVED  3u    /* *val = received byte. Return 0 = ACK, negative = NACK */
#define KW_I2C_TARGET_STOP            4u    /* STOP or a repeated START has ended the exchange: reset your state */
/* The one callback of a target. arg: the pointer given to kw_i2c_target_register(); event: KW_I2C_TARGET_*; val: see
 * there. It runs in the interrupt handler of the controller, with interrupts masked and the handler lock of the driver
 * held, while the clock of the bus stands still: it returns quickly and calls no kw_i2c_*() function of the same bus. */
typedef int (*kw_i2c_target_cb_t)(void *arg, uint32_t event, uint8_t *val);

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
    /* Begins to answer to the 7-bit address own_addr; the events go to kw_i2c_target_event(). KW_OK, or < 0 and nothing
     * has changed. Thread. NULL in a driver or an image without the target role. */
    int (*target_enable)(const struct kw_device *dev, uint16_t own_addr);
    /* Stops answering. When it returns, no handler is inside kw_i2c_target_event() and none will call it. KW_OK. Thread. */
    int (*target_disable)(const struct kw_device *dev);
};

/* Class part of a bus: the FIRST member of struct <driver>_data of every I2C controller driver. 44 bytes, with
 * KW_CFG_I2C_TARGET 52. */
struct kw_i2c_bus {
    kw_drv_mutex_t lock;            /* one transfer at a time (recursive) */
    uint32_t hz;                    /* speed in force, as it was asked for */
    uint16_t timeout_ms;            /* allowance per message beyond its own bit times; first KW_CFG_I2C_TIMEOUT_MS */
    uint16_t byte_us;               /* 9 bit times in microseconds, rounded up: at most 64286 */
    uint16_t max_len;               /* longest message of the controller; 0 = 65535 */
    uint8_t  max_msgs;              /* most messages per transfer; 0 = no limit */
    uint8_t  caps;                  /* KW_I2C_CAP_* */
#if KW_CFG_I2C_TARGET
    kw_i2c_target_cb_t target_cb;   /* NULL: no target registered */
    void    *target_arg;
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
/* For suspend(): 1 if a target is registered, then the driver returns KW_EBUSY; else 0. Asked under kw_i2c_bus_lock(): a
 * registration that has begun is complete then, and none begins while the device is not ready. Thread. */
int  kw_i2c_bus_has_target(const struct kw_device *dev);
#if KW_CFG_I2C_TARGET
/* Hands one event of the target role to the registered target and returns its result. event, val: KW_I2C_TARGET_*. Without
 * a target: KW_ENODEV for the two write events, which the driver answers with NACK, and 0 for the others with *val
 * untouched: the driver sends the 0xFF that it has put there. The driver may hold its handler lock. Interrupt handler. */
int  kw_i2c_target_event(const struct kw_device *dev, uint32_t event, uint8_t *val);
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
/* target_enable() of the driver, or KW_ENOTSUP. Thread. */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_target_enable(const struct kw_device *dev, uint16_t own_addr)
{
    const struct kw_i2c_ops *ops = KW_API(dev, struct kw_i2c_ops);

    return ops->target_enable != NULL ? ops->target_enable(dev, own_addr) : KW_ENOTSUP;
}
/* target_disable() of the driver, or KW_ENOTSUP. Thread. */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_target_disable(const struct kw_device *dev)
{
    const struct kw_i2c_ops *ops = KW_API(dev, struct kw_i2c_ops);

    return ops->target_disable != NULL ? ops->target_disable(dev) : KW_ENOTSUP;
}
#endif

/* ---- the system as controller ------------------------------------------------------------------------- */
/* Runs a transfer of num messages (1 or more) with the 7-bit address addr (0 to 0x7F). Never repeats one by itself. KW_OK;
 *   KW_EINVAL    addr above 0x7F, no message, a message with a length and no buffer
 *   KW_ENOTSUP   a message of length 0, too long, or too many of them for this controller
 *   KW_ENODEV    nobody has acknowledged the address, or the controller is not ready
 *   KW_EIO       a data byte was not acknowledged; the bytes before it have arrived
 *   KW_EAGAIN    another controller has won the bus: the caller may try again
 *   KW_EBUSY     the bus is not free, or a STOP is still owed because the clock line was held: kw_i2c_recover()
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

/* ---- the system as target (KW_CFG_I2C_TARGET; without it both return KW_ENOTSUP) ------------------------- */
/* Makes the controller answer to the 7-bit address own_addr and hand the events to cb(arg, ...); what cb may do stands at
 * kw_i2c_target_cb_t. One target per controller. As long as it is registered the controller cannot be suspended or lose
 * its driver. KW_OK; KW_EBUSY: one is registered; KW_ENOTSUP: the controller cannot do it; KW_EINVAL: own_addr above 0x7F
 * or no cb; KW_ENODEV; KW_EISR. Thread. */
int kw_i2c_target_register(const struct kw_device *bus, uint16_t own_addr, kw_i2c_target_cb_t cb, void *arg);
/* Stops answering. When it returns, the callback is not running and will not be called again. KW_OK; KW_EINVAL: none is
 * registered; KW_EISR. Thread, never the callback. */
int kw_i2c_target_unregister(const struct kw_device *bus);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, called by kw_dev_cb_purge(): unregisters every target whose callback or argument lies in
 * [lo, hi), as kw_i2c_target_unregister() does. Returns their number. Thread. */
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
#endif

#endif /* KW_DRIVERS_I2C_H */
