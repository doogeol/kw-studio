/**
 * @file
 * \~english @brief kw-rtos register access: the ONLY way a driver touches memory-mapped registers.
 *
 *           On the target every access is one volatile load or store of exactly the named width, on the host (KW_CFG_SIM_BUS = 1)
 *           a call of the simulated bus. ADDRESS FIRST, then the value. An address is a bus address: the base of the device's
 *           configuration plus an offset, aligned to the width. Everything here may be called in any context, also before
 *           kw_kernel_init().
 *
 *           There is no 64-bit and no big-endian access. A write is not followed by a barrier: where registers and memory must be
 *           ordered (DMA), the calls of kw/dma_map.h do it.
 * \~korean  @brief kw-rtos 드라이버는 이 인터페이스로만 메모리 매핑 레지스터에 접근한다.
 *           타깃에서는 매번 지정한 폭으로 정확히 한 번 volatile 읽기나 쓰기를 수행하고, 호스트(KW_CFG_SIM_BUS = 1)에서는
 *           시뮬레이션 버스를 호출한다. 주소를 먼저 쓰고 값을 뒤에 쓴다. 주소는 장치 설정의 기준 주소에 오프셋을 더한 버스
 *           주소이며 접근 폭에 맞게 정렬해야 한다. 모두 kw_kernel_init() 전을 포함해 어떤 문맥에서도 호출할 수 있다. 64비트
 *           접근과 빅엔디언 접근은 지원하지 않는다. 쓰기 뒤에 배리어를 넣지 않는다. DMA처럼 레지스터와 메모리 사이의 순서가
 *           중요할 때는 kw/dma_map.h의 함수가 처리한다.
 */
#ifndef KW_REG_H
#define KW_REG_H

#include <stdint.h>
#include <kw/kw_config.h>

/* ---- bits and fields ------------------------------------------------------------------------------
 * 비트와 필드 */
/**
 * \~english @brief Bit n, 0 <= n <= 31.
 * \~korean  @brief 비트 n이다.
 *           범위는 0 <= n <= 31이다.
 */
#define KW_BIT(n)           (1u << (n))
/**
 * \~english @brief Bits high..low inclusive, 0 <= low <= high <= 31.
 * \~korean  @brief high부터 low까지 양 끝을 포함한 비트다.
 *           범위는 0 <= low <= high <= 31이다.
 */
#define KW_MASK(high, low)  ((0xFFFFFFFFu >> (31 - (high))) & (0xFFFFFFFFu << (low)))
/**
 * \~english @brief Lowest set bit of a mask.
 * \~korean  @brief 마스크에서 1인 가장 낮은 비트다.
 */
#define KW_MASK_LSB(mask)   ((mask) & (0u - (mask)))
/**
 * \~english @brief The mask alone defines a field.
 *           It must be a non-zero compile-time constant: then the multiply and divide below are shifts. A variable mask does not
 *           compile ("bit-field ... not an integer constant"). This macro is a constant expression of value 0, so the field
 *           macros also work in static initialisers, _Static_assert and case labels.
 * \~korean  @brief 마스크 하나로 필드를 정의한다.
 *           0이 아닌 컴파일 시간 상수여야 아래의 곱셈과 나눗셈이 시프트가 된다. 변수 마스크는 컴파일되지 않는다("bit-field ...
 *           not an integer constant"). 이 매크로는 값이 0인 상수식이므로 필드 매크로를 정적 초기화식, _Static_assert, case
 *           레이블에서도 쓸 수 있다.
 */
#define KW_MASK_CONST(mask) \
    ((uint32_t)(0u * sizeof(struct { int mask_must_be_a_constant : (__builtin_constant_p(mask) ? 1 : -1); })))
/**
 * \~english @brief Value of the field inside a register value.
 * \~korean  @brief 레지스터 값 안의 필드 값이다.
 */
#define KW_FIELD_GET(mask, reg)     ((((reg) & (mask)) / KW_MASK_LSB(mask)) + KW_MASK_CONST(mask))
/**
 * \~english @brief A value moved to the place of the field; bits that do not fit are cut.
 * \~korean  @brief 값을 필드 위치로 옮긴다.
 *           들어가지 않는 비트는 잘린다.
 */
#define KW_FIELD_PREP(mask, value)  ((((uint32_t)(value) * KW_MASK_LSB(mask)) & (mask)) + KW_MASK_CONST(mask))
/**
 * \~english @brief Largest value the field can hold.
 * \~korean  @brief 필드에 들어가는 최댓값이다.
 */
#define KW_FIELD_MAX(mask)          ((uint32_t)((mask) / KW_MASK_LSB(mask)))
/**
 * \~english @brief 1 if the value fits into the field, else 0.
 * \~korean  @brief 값이 필드에 들어가면 1, 아니면 0이다.
 */
#define KW_FIELD_FIT(mask, value)   ((uint32_t)(value) <= KW_FIELD_MAX(mask))

/* ---- single accesses ------------------------------------------------------------------------------
 * 단일 접근 */
/**
 * \~english @brief kw_reg_read8/16/32(addr) returns the value of the register, kw_reg_write8/16/32(addr, value) stores it.
 * \~korean  @brief kw_reg_read8/16/32(addr)는 레지스터 값을 반환하고 kw_reg_write8/16/32(addr, value)는 값을 저장한다.
 */
#if KW_CFG_SIM_BUS
/**
 * \~english @brief The simulated bus (arch/sim): one access of 1, 2 or 4 bytes.
 *           For this header only.
 * \~korean  @brief 시뮬레이션 버스(arch/sim)에서 1, 2 또는 4바이트를 한 번에 접근한다.
 *           이 헤더 전용이다.
 */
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

/* ---- read-modify-write: NOT atomic ----------------------------------------------------------------
 * 읽기, 수정, 쓰기 순으로 처리하며 원자적이지 않다. */
/**
 * \~english @brief One read and one write.
 *           The caller excludes every other writer of the register: the lock of the driver, or kw_drv_spin_lock() if the
 *           interrupt handler writes it, too. Never on a register with write-1-to-clear bits or with bits that change by
 *           themselves. update: the bits of `mask` take those of `value`, the others stay. set: `bits` become 1. clear: `bits`
 *           become 0.
 * \~korean  @brief 한 번 읽고 한 번 쓴다.
 *           호출자가 드라이버 잠금으로 같은 레지스터에 대한 다른 쓰기를 모두 막는다. 인터럽트 핸들러도 쓰면 kw_drv_spin_lock()을
 *           쓴다. 1을 쓰면 지워지는 비트나 스스로 바뀌는 비트가 있는 레지스터에는 절대 쓰지 않는다. update는 `mask`의 비트만
 *           `value`의 해당 비트로 바꾸고 나머지는 유지한다. set은 `bits`를 1로, clear는 `bits`를 0으로 바꾼다.
 */
static inline void kw_reg_update32(uintptr_t addr, uint32_t mask, uint32_t value)
{
    kw_reg_write32(addr, (kw_reg_read32(addr) & ~mask) | (value & mask));
}
static inline void kw_reg_set32(uintptr_t addr, uint32_t bits)   { kw_reg_update32(addr, bits, bits); }
static inline void kw_reg_clear32(uintptr_t addr, uint32_t bits) { kw_reg_update32(addr, bits, 0u); }

/**
 * \~english @brief The same for a 16-bit register.
 * \~korean  @brief 16비트 레지스터에 같은 방식으로 적용한다.
 */
static inline void kw_reg_update16(uintptr_t addr, uint16_t mask, uint16_t value)
{
    kw_reg_write16(addr, (uint16_t)((kw_reg_read16(addr) & ~mask) | (value & mask)));
}
static inline void kw_reg_set16(uintptr_t addr, uint16_t bits)   { kw_reg_update16(addr, bits, bits); }
static inline void kw_reg_clear16(uintptr_t addr, uint16_t bits) { kw_reg_update16(addr, bits, 0u); }

/**
 * \~english @brief The same for an 8-bit register.
 * \~korean  @brief 8비트 레지스터에 같은 방식으로 적용한다.
 */
static inline void kw_reg_update8(uintptr_t addr, uint8_t mask, uint8_t value)
{
    kw_reg_write8(addr, (uint8_t)((kw_reg_read8(addr) & ~mask) | (value & mask)));
}
static inline void kw_reg_set8(uintptr_t addr, uint8_t bits)   { kw_reg_update8(addr, bits, bits); }
static inline void kw_reg_clear8(uintptr_t addr, uint8_t bits) { kw_reg_update8(addr, bits, 0u); }

/**
 * \~english @brief Value of one field of a 32-bit register.
 *           `mask` is a constant, see KW_MASK_CONST().
 * \~korean  @brief 32비트 레지스터의 필드 하나의 값이다.
 *           `mask`는 상수여야 한다. KW_MASK_CONST()를 참고한다.
 */
#define KW_REG_FIELD_GET32(addr, mask)          KW_FIELD_GET(mask, kw_reg_read32(addr))
/**
 * \~english @brief Changes one field of a 32-bit register: kw_reg_update32() with all it says.
 * \~korean  @brief 32비트 레지스터의 필드 하나를 바꾼다.
 *           kw_reg_update32()의 모든 조건이 적용된다.
 */
#define KW_REG_FIELD_SET32(addr, mask, value)   kw_reg_update32(addr, mask, KW_FIELD_PREP(mask, value))

/* ---- FIFO registers: the same address, count times ------------------------------------------------
 * FIFO 레지스터의 같은 주소에 count번 접근한다. */
/**
 * \~english @brief `buf` may have any alignment.
 * \~korean  @brief `buf`는 정렬 제약이 없다.
 */

/**
 * \~english @brief Reads the 8-bit register `count` times into buf.
 * \~korean  @brief 8비트 레지스터를 `count`번 읽어 buf에 넣는다.
 */
void kw_reg_read_rep8(uintptr_t addr, uint8_t *buf, uint32_t count);
/**
 * \~english @brief Writes `count` bytes of buf, one after the other, to the 8-bit register.
 * \~korean  @brief buf의 `count`바이트를 차례대로 8비트 레지스터에 쓴다.
 */
void kw_reg_write_rep8(uintptr_t addr, const uint8_t *buf, uint32_t count);
/**
 * \~english @brief Reads the 32-bit register `words` times into buf: 4 bytes each, least significant byte first.
 * \~korean  @brief 32비트 레지스터를 `words`번 읽어 buf에 넣는다.
 *           한 번에 4바이트씩 최하위 바이트부터 넣는다.
 */
void kw_reg_read_rep32(uintptr_t addr, uint8_t *buf, uint32_t words);
/**
 * \~english @brief Writes `words` words of 4 bytes from buf, least significant byte first, to the 32-bit register.
 * \~korean  @brief buf에서 4바이트 워드 `words`개를 최하위 바이트부터 32비트 레지스터에 쓴다.
 */
void kw_reg_write_rep32(uintptr_t addr, const uint8_t *buf, uint32_t words);

/* ---- wait for bits --------------------------------------------------------------------------------
 * 비트 대기 */
/**
 * \~english @brief Reads the register until (register & mask) == value.
 *           KW_OK, or KW_ETIMEOUT: never before `timeout_us` microseconds have passed, and the register was read once more after
 *           them. Spins in steps of 1 us and needs no clock. In a thread for waits of up to about 1 ms; longer ones belong to
 *           kw_drv_wait() of kw/drv_os.h.
 * \~korean  @brief (register & mask) == value가 될 때까지 레지스터를 읽는다.
 *           성공하면 KW_OK다. `timeout_us`마이크로초가 지나고 레지스터를 한 번 더 읽은 뒤에만 KW_ETIMEOUT을 반환한다. 1 us씩
 *           반복하며 별도 시계가 필요 없다. 스레드에서는 약 1 ms 이내의 대기에 쓰고 더 긴 대기는 kw/drv_os.h의 kw_drv_wait()를
 *           쓴다.
 */
int kw_reg_poll8(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
int kw_reg_poll16(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);
int kw_reg_poll32(uintptr_t addr, uint32_t mask, uint32_t value, uint32_t timeout_us);

#endif /* KW_REG_H / KW_REG_H 헤더 가드 끝. */
