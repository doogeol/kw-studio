/* Class "mmc" (KW_CLASS_MMC): eMMC host controllers. The contract between a controller driver (drivers/mmc) and the eMMC
 * subsystem (subsys/emmc), which owns the protocol, the lock and every wait for the device.
 *
 * Who uses what: a user of the storage calls kw_part_*() or kw_emmc_*() (kw/emmc.h) and nothing of this header. A host driver
 * embeds struct kw_mmc_host as the first member of its data, fills in struct kw_mmc_ops, and calls the functions at the end:
 * kw_mmc_host_init() first and kw_emmc_attach() last in probe(), kw_emmc_attach() in resume(), kw_emmc_detach() in suspend()
 * and remove().
 *
 * A host sends one command per request and nothing on its own: no stop command, no block count, no retry, no wait for the end
 * of the busy phase. All of that is the same for every controller and lives in the subsystem.
 *
 * "Thread" is a thread that may block (kw_drv_can_block() is 1) and holds no spinlock. Nothing here runs in an interrupt
 * handler, with interrupts masked or before the scheduler. In probe() and resume() the interrupt line of the device is off:
 * kw_drv_wait() polls then and runs the handler on the stack of the caller. */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/span.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_MMC_BLOCK 512u               /* bytes per block of every data phase */

/* kw_mmc_req.flags, bits 4:0: the response. */
#define KW_MMC_RSP_PRESENT 0x01u        /* a response is expected */
#define KW_MMC_RSP_136     0x02u        /* 136 bits (R2) */
#define KW_MMC_RSP_CRC     0x04u        /* check its CRC7 */
#define KW_MMC_RSP_BUSY    0x08u        /* the device may hold DAT0 low afterwards. A host does NOT wait
                                         * for the end of busy: the caller polls card_busy() */
#define KW_MMC_RSP_OPCODE  0x10u        /* check the command index in the response */
/* The responses of the eMMC commands. */
#define KW_MMC_RSP_NONE    0u
#define KW_MMC_RSP_R1      (KW_MMC_RSP_PRESENT | KW_MMC_RSP_CRC | KW_MMC_RSP_OPCODE)
#define KW_MMC_RSP_R1B     (KW_MMC_RSP_R1 | KW_MMC_RSP_BUSY)
#define KW_MMC_RSP_R2      (KW_MMC_RSP_PRESENT | KW_MMC_RSP_136 | KW_MMC_RSP_CRC)
#define KW_MMC_RSP_R3      KW_MMC_RSP_PRESENT
/* kw_mmc_req.flags, bits 7:5. */
#define KW_MMC_DATA_READ   0x20u        /* data phase device -> host, req->blocks blocks into req->buf */
#define KW_MMC_DATA_WRITE  0x40u        /* data phase host -> device, req->blocks blocks from req->buf */
#define KW_MMC_F_INIT      0x80u        /* send 80 clocks before the command (first CMD0 after power-on) */

/* kw_mmc_req.err: what went wrong, set by the host together with a result other than KW_OK. */
#define KW_MMC_ERR_RSP_TIMEOUT  0x01u   /* no response within 64 clocks */
#define KW_MMC_ERR_RSP_CRC      0x02u   /* response CRC */
#define KW_MMC_ERR_RSP_BAD      0x04u   /* response end bit, index mismatch, malformed */
#define KW_MMC_ERR_DATA_TIMEOUT 0x08u   /* data did not start or stalled (hardware time-out) */
#define KW_MMC_ERR_DATA_CRC     0x10u   /* read data CRC; write: negative or missing CRC status */
#define KW_MMC_ERR_DATA_END     0x20u   /* start bit or end bit of a data block */
#define KW_MMC_ERR_FIFO         0x40u   /* FIFO overrun / underrun, DMA bus or descriptor error */
#define KW_MMC_ERR_HOST         0x80u   /* the controller did not take or finish the command in the
                                         * software limit (start bit stuck, inhibit stuck, no interrupt) */

/* One command with its optional data phase. The caller fills arg, buf, blocks, timeout_ms, opcode
 * and flags; the host fills resp and err. Storage of the caller; not kept after the call. */
struct kw_mmc_req {                     /* 32 bytes (pointers of 4 bytes) */
    uint32_t arg;                       /* command argument */
    uint32_t resp[4];                   /* 48-bit response: resp[0] = its 32 payload bits (device status,
                                         * OCR). 136-bit response: resp[3] = bits 127:96 ... resp[0] = bits
                                         * 31:0 of the CID / CSD register, bit numbers as in JEDEC; bits 7:0
                                         * (CRC7, end bit) are undefined. Valid after KW_OK. After any other
                                         * result resp[0] is 0, or the 48-bit response if one arrived intact
                                         * before the data phase failed (the device's reason is in it) */
    void    *buf;                       /* blocks x 512 bytes at ANY alignment; not modified by a write.
                                         * Ignored without a data flag */
    uint16_t blocks;                    /* 1 .. host->max_blocks with a data flag */
    uint16_t timeout_ms;                /* software limit of the data phase, 1 .. 65535 ms; without data
                                         * phase unused (the host allows 10 ms for the response) */
    uint8_t  opcode;                    /* command index 0 .. 63 */
    uint8_t  flags;                     /* KW_MMC_RSP_* | KW_MMC_DATA_* | KW_MMC_F_INIT */
    uint8_t  err;                       /* KW_MMC_ERR_*; 0 after KW_OK */
    uint8_t  reserved;                  /* 0 */
};

/* Values of kw_mmc_ios.timing and .power. */
#define KW_MMC_TIMING_LEGACY 0u         /* up to 26 MHz, backward-compatible timing */
#define KW_MMC_TIMING_HS     1u         /* high speed SDR, up to 52 MHz */
#define KW_MMC_POWER_OFF     0u         /* bus power off (a host without power control stops the clock) */
#define KW_MMC_POWER_ON      1u

/* Bus conditions, for set_ios: 8 bytes. */
struct kw_mmc_ios {
    uint32_t clock_hz;                  /* the card clock must not exceed this; 0 = clock stopped */
    uint8_t  bus_width;                 /* 1, 4 or 8 data lines */
    uint8_t  timing;                    /* KW_MMC_TIMING_* */
    uint8_t  power;                     /* KW_MMC_POWER_* */
    uint8_t  reserved;                  /* 0 */
};

/* Table of a host controller driver. The subsystem calls every operation with the lock of the host held, so a driver needs no
 * lock for its own state but the spinlock that it shares with its handler. The mandatory operations come first
 * ("mandatory-ops": 3 in classes.json); new ones are appended. */
struct kw_mmc_ops {
    /* Send one command, move its data, return when the response (and the data phase) ended. Does not
     * wait for busy, sends no other command (no stop, no CMD23) and does not retry. After any result
     * but KW_OK and KW_ENODEV the controller is idle again and clean (FIFO / lines reset, causes
     * cleared), and has said so: its reset bits read 0 from a controller that still answers. The
     * DEVICE may still be in a data state: the caller recovers it. A command with opcode 12 or 13 is
     * issued even while the previous data transfer has not ended.
     * KW_OK; KW_ETIMEOUT: no response (err RSP_TIMEOUT), the data phase timed out (DATA_TIMEOUT) or
     * the software limit passed (HOST); KW_EIO: any other KW_MMC_ERR_*; KW_EINVAL: blocks 0 or above
     * host->max_blocks with a data flag, both data flags; KW_EGUARD: the descriptors for the internal DMA
     * did not match the buffer, a trip (kw/guard.h): nothing was sent (err HOST), and it is not tried
     * again; KW_ENODEV: the internal DMA did not confirm its
     * stop, in this request or an earlier one. The controller is switched off until the system is reset;
     * nothing more is sent (err HOST). The buffer is the caller's. Never KW_EISR: the lock has already refused a
     * caller that may not block. Thread; with the interrupt line off (probe, resume) it polls. */
    int (*request)(const struct kw_device *dev, struct kw_mmc_req *req);
    /* Apply the bus conditions; returns when the clock is stable. Stores the card clock really set in
     * host->actual_hz (highest rate not above clock_hz; 0 when stopped). Must not be called while a
     * transfer runs, nor within 8 card clocks of the last one: the clock may stop at once, and the caller has
     * left the device that time. While the device is busy only the first call of an identification is allowed
     * (400 kHz, 1 line, legacy timing; CMD0 follows): a device stuck in its programming state cannot
     * be reached otherwise. KW_OK; KW_EINVAL: width the board does not wire, clock below the lowest
     * rate; KW_ETIMEOUT: the controller did not take the clock change; KW_ENODEV: as for request. Thread. */
    int (*set_ios)(const struct kw_device *dev, const struct kw_mmc_ios *ios);
    /* Level of DAT0 now: 1 = low (the device is busy), 0 = high, or the controller is switched off for good
     * (KW_ENODEV of request). Never blocks. Thread. */
    int (*card_busy)(const struct kw_device *dev);
    /* Optional: NULL when the controller has no reset output. Pulse RST_n: low for at least 1 us, high,
     * then at least 200 us; the clock keeps its state. The device obeys only if its EXT_CSD[162] is 1.
     * KW_OK; KW_ENOTSUP: this instance lacks the pin control; KW_ENODEV: as for request. Thread. */
    int (*hw_reset)(const struct kw_device *dev);
};
_Static_assert(sizeof(struct kw_mmc_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/* What the subsystem knows about the device behind a host: 64 bytes. Private to subsys/emmc. */
struct kw_emmc_card {
    uint32_t cid[4];                    /* CID as kw_mmc_req.resp; bits 7:0 of cid[0] stored as 0 */
    uint32_t sec_count;                 /* blocks of the user area */
    uint32_t boot_blocks;               /* blocks of EACH boot area: 256 x BOOT_SIZE_MULT; 0 = none */
    uint32_t hz;                        /* card clock for data transfer; written by attach only */
    uint16_t cmd6_ms;                   /* limit of a CMD6 busy: max(10 x [248], 500) */
    uint16_t part_ms;                   /* limit of a partition switch: max(10 x [199], 500) */
    uint8_t  state;                     /* KW_EMMC_ST_* */
    uint8_t  flags;                     /* KW_EMMC_F_* */
    uint8_t  part_cfg;                  /* PARTITION_CONFIG [179] bits 7:3 as read: compared, never written */
    uint8_t  rev;                       /* EXT_CSD_REV [192] */
    uint8_t  width;                     /* 1, 4, 8: in force */
    uint8_t  timing;                    /* KW_MMC_TIMING_*: in force */
    uint8_t  power_class;               /* value written to [187], 0 = default class */
    uint8_t  fails;                     /* re-initialisations that failed in a row */
    uint8_t  trim_mult;                 /* TRIM_MULT [232] */
    uint8_t  device_type;               /* DEVICE_TYPE [196] */
    uint8_t  sleep_exp;                 /* SLEEP_NOTIFICATION_TIME [216]: 10 us x 2^n (rev >= 7) */
    uint8_t  lost;                      /* cache option: a CMD0 dropped acknowledged data; reported once */
    uint8_t  area;                      /* the area that is selected, as the device has confirmed it: 0 to 2; 0xFF: a CMD6
                                         * that changes it is under way or has failed */
    uint8_t  size_doubt;                /* kw_emmc_info.size_doubt */
    uint8_t  shift;                     /* what a command says for block n is n << shift: 0 with KW_EMMC_F_SECTOR, else 9. The
                                         * last check compares the two */
    uint8_t  reserved;
    struct kw_seal top_user, top_boot;  /* sec_count and boot_blocks once more, from the second reading of the device: for
                                         * the last check before a command (kw/guard.h) */
};
/* Values of kw_emmc_card.state. */
#define KW_EMMC_ST_NONE     0u          /* not attached (never probed, suspended, removed) */
#define KW_EMMC_ST_READY    1u          /* in transfer state, modes set, user area selected */
#define KW_EMMC_ST_STALE    2u          /* must be re-initialised before the next command */
#define KW_EMMC_ST_QUIET    3u          /* kw_emmc_quiesce() ran: refused until kw_emmc_restart() */
#define KW_EMMC_ST_FAILED   4u          /* re-initialisation failed twice: KW_EIO until resume */
/* Bits of kw_emmc_card.flags and kw_emmc_info.flags. */
#define KW_EMMC_F_SECTOR    0x01u       /* addresses are sector numbers (OCR bit 30), else byte addresses */
#define KW_EMMC_F_CACHE     0x02u       /* the volatile cache is on */
#define KW_EMMC_F_TRIM      0x04u       /* SEC_FEATURE_SUPPORT bit 4 */
#define KW_EMMC_F_DISCARD   0x08u       /* EXT_CSD_REV >= 6 */
#define KW_EMMC_F_RST_N     0x10u       /* RST_n_FUNCTION [162] == 1 */
#define KW_EMMC_F_NOTIFY    0x20u       /* POWER_OFF_NOTIFICATION [34] was set to 1 */
#define KW_EMMC_F_REL_WR    0x40u       /* WR_REL_PARAM bit 2 (EN_REL_WR) */
#define KW_EMMC_F_DIRTY     0x80u       /* cache option: written since the last flush */

/* Bits of kw_mmc_host.caps: what the controller can do on this board. */
#define KW_MMC_CAP_4BIT     0x01u       /* 4 data lines are wired */
#define KW_MMC_CAP_8BIT     0x02u       /* 8 data lines are wired */
#define KW_MMC_CAP_HS       0x04u       /* high-speed timing allowed (cap-mmc-highspeed) */
#define KW_MMC_CAP_HW_RESET 0x08u       /* hw_reset works on this board (cap-mmc-hw-reset) */
#define KW_MMC_CAP_DMA      0x10u       /* internal DMA is in use for aligned buffers */

/* Class part of a host: the FIRST member of the data of every host driver, so dev->data points at it. */
struct kw_mmc_host {
    kw_drv_mutex_t lock;                /* the device lock: every command sequence runs under it */
    kw_drv_spin_t  irq_lock;            /* interrupt handler against thread, see kw_drv_wait() */
    struct kw_drv_wait wait;            /* completion of the running request */
    uint32_t f_max;                     /* highest card clock for this board: max-frequency of the node */
    uint32_t actual_hz;                 /* card clock in force, 0 = stopped; written by set_ios */
    uint16_t max_blocks;                /* most blocks per request, 1 .. 65535; written by the driver */
    uint8_t  caps;                      /* KW_MMC_CAP_* */
    uint8_t  stuck;                     /* KW_MMC_STUCK_*: the controller did not confirm a stop of its internal DMA. Its
                                         * clocks are off until the system is reset; kept over a new probe. 0: it works */
    struct kw_emmc_card card;
};
/* Values of kw_mmc_host.stuck. */
#define KW_MMC_STUCK_FENCED 1u          /* its bus clock is off at the clock controller */
#define KW_MMC_STUCK_LOOSE  2u          /* nothing keeps it from the bus: what it was given stays mapped */

#ifndef KW_MODULE_BUILD
/* The operations through the table of the device: one jump. For the eMMC subsystem only, with the lock of the host held; not
 * for modules. Results and contexts are those of struct kw_mmc_ops. */
/* One command with its optional data phase. */
static inline __attribute__((always_inline)) int kw_mmc_request(const struct kw_device *dev, struct kw_mmc_req *req)
{
    return KW_API(dev, struct kw_mmc_ops)->request(dev, req);
}
/* Applies the bus conditions. */
static inline __attribute__((always_inline)) int kw_mmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    return KW_API(dev, struct kw_mmc_ops)->set_ios(dev, ios);
}
/* Returns 1 while the device holds DAT0 low, else 0. */
static inline __attribute__((always_inline)) int kw_mmc_card_busy(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_mmc_ops)->card_busy(dev);
}
/* Pulses RST_n. Also KW_ENOTSUP when the driver has no such operation. */
static inline __attribute__((always_inline)) int kw_mmc_hw_reset(const struct kw_device *dev)
{
    const struct kw_mmc_ops *ops = KW_API(dev, struct kw_mmc_ops);

    return ops->hw_reset != NULL ? ops->hw_reset(dev) : KW_ENOTSUP;
}
#endif

/* ---- what a host driver calls ---------------------------------------------------------------------- */
/* Prepares the class part, struct kw_mmc_host at dev->data: the lock, card state "none", and 0 in every other member but
 * `stuck`, which keeps its value; the driver fills f_max, max_blocks and caps afterwards. First thing in probe(). Thread. */
void kw_mmc_host_init(const struct kw_device *dev);
#if KW_CFG_MMC_DMA
/* For a host driver whose internal DMA did not confirm its stop, behind its clock disables. fenced: 1 if the bus clock of the
 * node is a clock that can be switched off and its disable returned KW_OK. flags: of the request. Latches host->stuck; from
 * then on the driver touches no register and switches no clock on: probe() and resume() answer KW_EIO.
 * Not fenced and a read: kw_fatal_hook(7), because the buffer of the request goes back to a caller while the controller may
 * still write it. Thread, the lock of the host held. */
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags);
#endif
/* Takes the lock of the device, under which every command sequence runs. The driver takes it in suspend() and remove().
 * KW_OK; KW_EISR: NOT taken, the caller may not block (an interrupt handler, interrupts masked, a spinlock held, before the
 * scheduler runs). Thread. */
__attribute__((warn_unused_result)) int kw_mmc_host_lock(const struct kw_device *dev);
/* Releases it; the caller holds it. Thread. */
void kw_mmc_host_unlock(const struct kw_device *dev);
/* Identify and set up the device behind a host whose controller is initialised (end of probe and of
 * resume). Takes the lock itself. After an error it repeats the sequence from CMD0, up to
 * KW_CFG_EMMC_RETRIES times. Needs 930 bytes of stack. KW_OK: the card is ready; KW_ENODEV: no device
 * answers (the driver returns it from probe: "not fitted"); KW_ENOTSUP: SPEC_VERS < 4, a 4K-native
 * device, no capacity stated, or KW_CFG_EMMC_BOOT_WP and a device that does not protect its boot areas;
 * KW_EIO / KW_ETIMEOUT: a device answers but cannot be set up or states its size differently when it is
 * asked again, or the controller does not finish a command; KW_EINVAL: the host refuses the clock or the
 * width, or its max_blocks is 0; KW_EISR: the caller may not block. Thread. */
int kw_emmc_attach(const struct kw_device *dev);
/* Give the device up before the controller stops (suspend, remove). The caller HOLDS the lock.
 * park != 0 (suspend): flush the cache, send the power-off notification and the sleep command as
 * the options say; KW_OK, or the error of the flush: then the card stays usable and the driver
 * refuses the suspend. park == 0 (remove): never fails. Afterwards the card state is "none", and the
 * driver may stop the card clock at once. Thread. */
int kw_emmc_detach(const struct kw_device *dev, int park);

#if KW_CFG_DRIVER_MODULES
/* What a loadable host driver calls instead of kw_driver_register(), whose arguments, results and context it has. Thread. */
int kw_mmc_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_MMC_H */
