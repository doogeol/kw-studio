/* kw-rtos register access: the ONLY way a driver touches memory-mapped registers.
 *
 * On the target every access is one volatile load or store of exactly the named width, on the host
 * (KW_CFG_SIM_BUS = 1) a call of the simulated bus. ADDRESS FIRST, then the value. An address is a bus address: the
 * base of the device's configuration plus an offset, aligned to the width. Everything here may be called in any
 * context, also before kw_kernel_init().
 *
 * There is no 64-bit and no big-endian access. A write is not followed by a barrier: where registers and memory must
 * be ordered (DMA), the calls of kw/dma_map.h do it. */
#ifndef KW_REG_H
#define KW_REG_H

#include <stdint.h>
#include "kw/kw_config.h"

/* ---- bits and fields ------------------------------------------------------------------------------ */
/* Bit n, 0 <= n <= 31. */
#define KW_BIT(n)           (1u << (n))
/* Bits high..low inclusive, 0 <= low <= high <= 31. */
#define KW_MASK(high, low)  ((0xFFFFFFFFu >> (31 - (high))) & (0xFFFFFFFFu << (low)))
/* Lowest set bit of a mask. */
#define KW_MASK_LSB(mask)   ((mask) & (0u - (mask)))
/* The mask alone defines a field. It must be a non-zero compile-time constant: then the multiply and divide below are
 * shifts. A variable mask does not compile ("bit-field ... not an integer constant"). This macro is a constant
 * expression of value 0, so the field macros also work in static initialisers, _Static_assert and case labels. */
#define KW_MASK_CONST(mask) \
    ((uint32_t)(0u * sizeof(struct { int mask_must_be_a_constant : (__builtin_constant_p(mask) ? 1 : -1); })))
/* Value of the field inside a register value. */
#define KW_FIELD_GET(mask, reg)     ((((reg) & (mask)) / KW_MASK_LSB(mask)) + KW_MASK_CONST(mask))
/* A value moved to the place of the field; bits that do not fit are cut. */
#define KW_FIELD_PREP(mask, value)  ((((uint32_t)(value) * KW_MASK_LSB(mask)) & (mask)) + KW_MASK_CONST(mask))
/* Largest value the field can hold. */
#define KW_FIELD_MAX(mask)          ((uint32_t)((mask) / KW_MASK_LSB(mask)))
/* 1 if the value fits into the field, else 0. */
#define KW_FIELD_FIT(mask, value)   ((uint32_t)(value) <= KW_FIELD_MAX(mask))

/* ---- single accesses ------------------------------------------------------------------------------ */
/* kw_reg_read8/16/32(addr) returns the value of the register, kw_reg_write8/16/32(addr, value) stores it. */
#if KW_CFG_SIM_BUS
/* The simulated bus (arch/sim): one access of 1, 2 or 4 bytes. For this header only. */
uint32_t kw_sim_bus_read(uintptr_t addr, uint32_t width);
void     kw_sim_bus_write(uintptr_t addr, uint32_t width, uint32_t value);

static inline uint8_t  kw_reg_read8(uintptr_t addr)  { return (uint8_t)kw_sim_bus_read(addr, 1u); }
static inline uint16_t kw_reg_read16(uintptr_t addr) { return (uint16_t)kw_sim_bus_read(addr, 2u); }
static inline uint32_t kw_reg_read32(uintptr_t addr) { return kw_sim_bus_read(addr, 4u); }
static inline void kw_reg_write8(uintptr_t addr, uint8_t value)   { kw_sim_bus_write(addr, 1u, value); }
static inline void kw_reg_write16(uintptr_t addr, uint16_t value) { kw_sim_bus_write(addr, 2u, value); }
static inline void kw_reg_write32(uintptr_t addr, uint32_t value) { kw_sim_bus_write(addr, 4u, value); }
#else
static inline uint8_t  kw_reg_read8(uintptr_t addr)  { return *(volatile uint8_t *)addr; }
static inline uint16_t kw_reg_read16(uintptr_t addr) { return *(volatile uint16_t *)addr; }
static inline uint32_t kw_reg_read32(uintptr_t addr) { return *(volatile uint32_t *)addr; }
static inline void kw_reg_write8(uintptr_t addr, uint8_t value)   { *(volatile uint8_t *)addr = value; }
static inline void kw_reg_write16(uintptr_t addr, uint16_t value) { *(volatile uint16_t *)addr = value; }
static inline void kw_reg_write32(uintptr_t addr, uint32_t value) { *(volatile uint32_t *)addr = value; }
#endif

/* ---- read-modify-write: NOT atomic ---------------------------------------------------------------- */
/* One read and one write. The caller excludes every other writer of the register: the lock of the driver, or
 * kw_drv_spin_lock() if the interrupt handler writes it, too. Never on a register with write-1-to-clear bits or with
 * bits that change by themselves.
 * update: the bits of `mask` take those of `value`, the others stay. set: `bits` become 1. clear: `bits` become 0. */
static inline void kw_reg_update32(uintptr_t addr, uint32_t mask, uint32_t value)
{
    kw_reg_write32(addr, (kw_reg_read32(addr) & ~mask) | (value & mask));
}
static inline void kw_reg_set32(uintptr_t addr, uint32_t bits)   { kw_reg_update32(addr, bits, bits); }
static inline void kw_reg_clear32(uintptr_t addr, uint32_t bits) { kw_reg_update32(addr, bits, 0u); }

/* The same for a 16-bit register. */
static inline void kw_reg_update16(uintptr_t addr, uint16_t mask, uint16_t value)
{
    kw_reg_write16(addr, (uint16_t)((kw_reg_read16(addr) & ~mask) | (value & mask)));
}
static inline void kw_reg_set16(uintptr_t addr, uint16_t bits)   { kw_reg_update16(addr, bits, bits); }
static inline void kw_reg_clear16(uintptr_t addr, uint16_t bits) { kw_reg_update16(addr, bits, 0u); }

/* The same for an 8-bit register. */
static inline void kw_reg_update8(uintptr_t addr, uint8_t mask, uint8_t value)
{
    kw_reg_write8(addr, (uint8_t)((kw_reg_read8(addr) & ~mask) | (value & mask)));
}
static inline void kw_reg_set8(uintptr_t addr, uint8_t bits)   { kw_reg_update8(addr, bits, bits); }
static inline void kw_reg_clear8(uintptr_t addr, uint8_t bits) { kw_reg_update8(addr, bits, 0u); }

/* Value of one field of a 32-bit register. `mask` is a constant, see KW_MASK_CONST(). */
#define KW_REG_FIELD_GET32(addr, mask)          KW_FIELD_GET(mask, kw_reg_read32(addr))
/* Changes one field of a 32-bit register: kw_reg_update32() with all it says. */
#define KW_REG_FIELD_SET32(addr, mask, value)   kw_reg_update32(addr, mask, KW_FIELD_PREP(mask, value))

/* ---- FIFO registers: the same address, count times ------------------------------------------------ */
/* `buf` may have any alignment. */

/* Reads the 8-bit register `count` times into buf. */
void kw_reg_read_rep8(uintptr_t addr, uint8_t *buf, uint32_t count);
/* Writes `count` bytes of buf, one after the other, to the 8-bit register. */
void kw_reg_write_rep8(uintptr_t addr, const uint8_t *buf, uint32_t count);
/* Reads the 32-bit register `words` times into buf: 4 bytes each, least significant byte first. */
void kw_reg_read_rep32(uintptr_t addr, uint8_t *buf, uint32_t words);
/* Writes `words` words of 4 bytes from buf, least significant byte first, to the 32-bit register. */
void kw_reg_write_rep32(uintptr_t addr, const uint8_t *buf, uint32_t words);

/* ---- wait for bits -------------------------------------------------------------------------------- */
/* Reads the register until (register & mask) == value. KW_OK, or KW_ETIMEOUT: never before `timeout_us` microseconds
 * have passed, and the register was read once more after them. Spins in steps of 1 us and needs no clock. In a thread
 * for waits of up to about 1 ms; longer ones belong to kw_drv_wait() of kw/drv_os.h. */
int kw_reg_poll8(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
int kw_reg_poll16(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
int kw_reg_poll32(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);

#endif /* KW_REG_H */
