/* The SMP registers of kw-emu-m3 in packet mode. Each CPU sees its own TX, result and RX registers.
 * kw-emu-m3 패킷 모드의 SMP 레지스터다. 코어마다 자기 TX, 결과, RX 레지스터가 보인다. */
#ifndef KW_QEMU_M3_C16_IPI_MAILBOX_H
#define KW_QEMU_M3_C16_IPI_MAILBOX_H

#include <stdint.h>

/* Only defer to a timer that continues to run on every idle core.
 * 모든 유휴 코어에서 계속 동작하는 타이머가 있을 때만 다음 틱으로 미룬다. */
#define KW_IPI_LOCAL_TICK (KW_ARM_SYSTICK && !KW_CFG_TICKLESS)

#define KW_IPI_REG(offset) (*(volatile uint32_t *)(KW_DT_IPI_REG_BASE + (offset)))

/* Shared virtual clock, independent of how many instructions the host executes per tick.
 * 호스트의 틱당 명령 수와 무관한 공용 가상 시계다. */
#define kw_board_time_us32() KW_IPI_REG(0x6c)

static inline uint64_t kw_board_time_us(void)
{
    uint32_t hi, lo;

    do {
        hi = KW_IPI_REG(0x70);
        lo = kw_board_time_us32();
    } while (hi != KW_IPI_REG(0x70));
    return ((uint64_t)hi << 32) | lo;
}

enum { KW_IPI_RESCHED = 1, KW_IPI_OFF = 2, KW_IPI_PEND = 4 };
enum { KW_IPI_HAS_FAST = 1, KW_IPI_HAS_CALL = 2, KW_IPI_HAS_WAKE = 4 };
enum { KW_IPI_OP_WAKE = 2, KW_IPI_OP_CALL = 3 };
enum { KW_IPI_SENT, KW_IPI_FULL, KW_IPI_OFFLINE, KW_IPI_INVALID };

static inline void kw_ipi_hw_ready(void)
{
    KW_IPI_REG(0x68) = 1;
    __asm volatile("dmb sy" : : : "memory");
}

static inline void kw_ipi_hw_fast(uint32_t dst, uint32_t reasons)
{
    __asm volatile("dmb sy" : : : "memory");
    KW_IPI_REG(0x64) = dst | (reasons << 8);
}

#undef kw_soc_ipi_send
#define kw_soc_ipi_send(core) kw_ipi_hw_fast((core), KW_IPI_RESCHED)

/* Caller masks local interrupts across this whole transaction, including the read of the result.
 * 결과를 읽을 때까지 호출자가 로컬 인터럽트를 마스킹한다. */
static inline uint32_t kw_ipi_hw_send(uint32_t dst, uint32_t op, uint32_t seq, uint32_t id, uint32_t generation)
{
    KW_IPI_REG(0x10) = op;
    KW_IPI_REG(0x14) = seq;
    KW_IPI_REG(0x18) = id;
    KW_IPI_REG(0x1c) = generation;
    __asm volatile("dmb sy" : : : "memory");
    KW_IPI_REG(0x20) = dst;
    return KW_IPI_REG(0x24);
}

static inline uint32_t kw_ipi_hw_status(void) { return KW_IPI_REG(0x28); }
static inline uint32_t kw_ipi_hw_take_fast(void) { return KW_IPI_REG(0x2c); }

static inline uint32_t kw_ipi_hw_masked(void) { return KW_IPI_REG(0x44); }
static inline void kw_ipi_hw_mask(uint32_t mask) { KW_IPI_REG(0x44) = mask; }
static inline uint32_t kw_ipi_hw_stat(uint32_t dst, uint32_t offset)
{
    return KW_IPI_REG(0x100u + 32u * dst + offset);
}

/* POP after copying the fields we need. seq is for tracing only.
 * 필요한 필드를 복사한 후 POP한다. seq는 추적 전용이다. */
struct kw_ipi_packet {
    uint32_t header, id, generation;
};

static inline struct kw_ipi_packet kw_ipi_hw_pop(uint32_t op)
{
    uint32_t offset = op == KW_IPI_OP_CALL ? 0x50u : 0x30u;
    struct kw_ipi_packet packet;

    packet.header = KW_IPI_REG(offset);
    packet.id = KW_IPI_REG(offset + 8);
    packet.generation = KW_IPI_REG(offset + 12);
    KW_IPI_REG(offset + 16) = 1;
    return packet;
}

#endif
