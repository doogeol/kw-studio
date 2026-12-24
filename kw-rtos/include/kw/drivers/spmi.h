/* Class "spmi" (KW_CLASS_SPMI): SPMI buses, the two-wire bus between a processor and its power management chips. The system
 * is the controller; a slave has 65536 registers of 8 bits and a number from 0 to 15 on the bus.
 *
 * kw_spmi_read(), kw_spmi_write() and kw_spmi_update() choose the commands by themselves and are what a consumer needs.
 * The calls below them send exactly one command of a given kind, for a slave that understands only some of them. Every
 * call takes the lock of the bus once and tests under it that the controller is ready. None repeats a command.
 *
 * Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the calling core
 * schedules, "any" also an interrupt handler. */
#ifndef KW_DRIVERS_SPMI_H
#define KW_DRIVERS_SPMI_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_os.h>

/* Base opcodes: the command byte of a sequence without the bits that carry a length, an address or data. */
#define KW_SPMI_CMD_EXT_WRITE   0x00u   /* 8-bit address, 1 to 16 bytes */
#define KW_SPMI_CMD_RESET       0x10u
#define KW_SPMI_CMD_SLEEP       0x11u
#define KW_SPMI_CMD_SHUTDOWN    0x12u
#define KW_SPMI_CMD_WAKEUP      0x13u
#define KW_SPMI_CMD_EXT_READ    0x20u   /* 8-bit address, 1 to 16 bytes */
#define KW_SPMI_CMD_EXT_WRITEL  0x30u   /* 16-bit address, 1 to 8 bytes */
#define KW_SPMI_CMD_EXT_READL   0x38u   /* 16-bit address, 1 to 8 bytes */
#define KW_SPMI_CMD_WRITE       0x40u   /* 5-bit address, 1 byte */
#define KW_SPMI_CMD_READ        0x60u   /* 5-bit address, 1 byte */
#define KW_SPMI_CMD_ZERO_WRITE  0x80u   /* register 0, 7 data bits */

/* The slave id that every call takes: bits 3:0 the number on the bus, plus */
#define KW_SPMI_SID_GROUP 0x80u     /* the number is that of a group: writes and commands only. The answer of the bus has
                                     * the opposite sense then: a member that saw an error reports it */
#define KW_SPMI_SID_NOACK 0x40u     /* a slave of version 1.0: it never acknowledges, so its answer is not looked at */

/* Returns the command byte on the wire for the base opcode op. addr: register address, used by the 5-bit forms; len:
 * number of data bytes, 1 to 16 (long forms: 1 to 8); d0: the 7 data bits of a write to register 0, ignored by every other
 * opcode. For controllers that send raw frames. Any context. */
static inline uint8_t kw_spmi_wire_cmd(uint8_t op, uint16_t addr, uint32_t len, uint8_t d0)
{
    if (op & 0x80u)
        return (uint8_t)(0x80u | (d0 & 0x7Fu));
    if (op & 0x40u)
        return (uint8_t)(op | (addr & 0x1Fu));
    if (op & 0x20u)
        return (uint8_t)(op | ((len - 1u) & ((op & 0x10u) ? 7u : 15u)));
    if (op & 0x10u)
        return op;
    return (uint8_t)(op | ((len - 1u) & 15u));
}

/* Operations of a controller driver, all mandatory: "mandatory-ops": 3 in classes.json. The class calls them with the bus
 * lock held, the controller ready and every range checked. opcode is a base opcode. KW_OK; KW_EIO: parity error, no answer,
 * command refused (with KW_SPMI_SID_GROUP: a member has reported an error); KW_ETIMEOUT: the controller never finished;
 * KW_ENOTSUP: an opcode that the IP cannot send. Thread or boot. */
struct kw_spmi_ops {
    /* KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN, _WAKEUP. */
    int (*cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid);
    /* KW_SPMI_CMD_READ, _EXT_READ, _EXT_READL: len bytes from addr into buf. A frame with a parity error or without an
     * answer is KW_EIO, never data. */
    int (*read_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
    /* KW_SPMI_CMD_WRITE, _EXT_WRITE, _EXT_WRITEL; _ZERO_WRITE with addr 0, len 1 and the 7-bit value in buf[0]. */
    int (*write_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, const uint8_t *buf,
                     uint32_t len);
};

/* Class part of a bus: the FIRST member of struct <driver>_data of every SPMI controller driver. 32 bytes. */
struct kw_spmi_bus {
    kw_drv_mutex_t lock;            /* one call at a time, with all commands that it takes (recursive) */
};

/* ---- what a controller driver calls ------------------------------------------------------------------- */
/* Prepares the class part. For probe(), once. Boot or thread. */
void kw_spmi_bus_init(const struct kw_device *dev);
/* For suspend() and remove(): waits for the call that is running and keeps others out until kw_spmi_bus_unlock(). KW_OK;
 * KW_EISR: not locked. The result must be used. Thread. */
__attribute__((warn_unused_result)) int kw_spmi_bus_lock(const struct kw_device *dev);
/* Releases what kw_spmi_bus_lock() took. Thread. */
void kw_spmi_bus_unlock(const struct kw_device *dev);
#if KW_CFG_DRIVER_MODULES
/* What a loadable SPMI controller driver calls instead of kw_driver_register(): same arguments, results, context. */
int kw_spmi_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* ---- controller calls of the class core ------------------------------------------------------------------ */
/* The operations above through the table of the device, for spmi_core.c: the bus lock is held. */
#ifndef KW_MODULE_BUILD
/* cmd() of the driver. Thread or boot. */
static inline __attribute__((always_inline)) int kw_spmi_ctlr_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid)
{
    return KW_API(dev, struct kw_spmi_ops)->cmd(dev, opcode, sid);
}
/* read_cmd() of the driver. Thread or boot. */
static inline __attribute__((always_inline)) int kw_spmi_ctlr_read_cmd(const struct kw_device *dev, uint8_t opcode,
                                                                       uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len)
{
    return KW_API(dev, struct kw_spmi_ops)->read_cmd(dev, opcode, sid, addr, buf, len);
}
/* write_cmd() of the driver. Thread or boot. */
static inline __attribute__((always_inline)) int kw_spmi_ctlr_write_cmd(const struct kw_device *dev, uint8_t opcode,
                                                                        uint8_t sid, uint16_t addr, const uint8_t *buf,
                                                                        uint32_t len)
{
    return KW_API(dev, struct kw_spmi_ops)->write_cmd(dev, opcode, sid, addr, buf, len);
}
#endif

/* ---- the bus -------------------------------------------------------------------------------------------------- */
/* Results of all calls: KW_OK; KW_EINVAL, before the bus is touched: a number above 15 or an unknown flag in sid, a read
 * with KW_SPMI_SID_GROUP, buf NULL, len 0, a range that leaves the address space, or what the call names; KW_EIO: parity
 * error, no slave has answered, or it has refused; KW_ETIMEOUT: the controller did not finish; KW_ENOTSUP: it cannot send
 * the command; KW_ENODEV: it is not ready; KW_EISR: the caller may not block. Thread or boot. */

/* Reads len registers (1 to 65536) from addr on into buf. The range is split into commands: up to 0xFF extended ones (at
 * most 16 bytes, never across 0x100), above it extended long ones (at most 8 bytes). It ends at the first that fails. */
int kw_spmi_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
/* Writes len registers (1 to 65536) from addr on, split like a read. If one command fails, those before it have arrived. A
 * write to a group that nobody belongs to returns KW_OK: the bus cannot tell "all have taken it" from "nobody is there". */
int kw_spmi_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);
/* Register addr = (register & ~mask) | (value & mask), read and written under one hold of the lock. Nothing is written if
 * nothing would change. KW_EINVAL also for a group. */
int kw_spmi_update(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t mask, uint8_t value);
/* Sends KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN or _WAKEUP. KW_EINVAL for every other opcode. */
int kw_spmi_command(const struct kw_device *bus, uint8_t sid, uint8_t opcode);

/* One command of the kind that the name says. */
/* Register read, addr 0 to 0x1F. */
int kw_spmi_reg_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *value);
/* Register write, addr 0 to 0x1F. */
int kw_spmi_reg_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t value);
/* Write of register 0, value 0 to 0x7F: the shortest command there is. */
int kw_spmi_reg0_write(const struct kw_device *bus, uint8_t sid, uint8_t value);
/* Extended read, len 1 to 16, addr + len at most 0x100. */
int kw_spmi_ext_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *buf, uint32_t len);
/* Extended write, len 1 to 16, addr + len at most 0x100. */
int kw_spmi_ext_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, const uint8_t *buf, uint32_t len);
/* Extended long read, len 1 to 8, addr + len at most 0x10000. */
int kw_spmi_extl_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
/* Extended long write, len 1 to 8, addr + len at most 0x10000. */
int kw_spmi_extl_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);

#endif /* KW_DRIVERS_SPMI_H */
