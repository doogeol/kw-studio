/*
 * kw-emu-m3: up to 16 Cortex-M3 cores that share one memory
 * kw-emu-m3: 메모리 하나를 함께 쓰는 Cortex-M3 코어 최대 16개
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * An invented chip for running multi-core firmware; no silicon has this
 * map. It follows hw/arm/mps2.c (one core) and hw/arm/armsse.c (several
 * containers with one CPU each).
 * 멀티코어 펌웨어용 가상 칩이다. 이 메모리 맵을 쓰는
 * 실제 칩은 없다. 단일 코어는 hw/arm/mps2.c를 따랐다.
 * CPU별 컨테이너는 hw/arm/armsse.c를 따랐다.
 *
 *   0x00000000  ROM         16 KB
 *   0x10000000  code RAM    property code-ram-size
 *   0x20000000  data RAM    property data-ram-size
 *   0x40000000  console     +0 W  output: the low byte
 *                           +4 W  ends the run; the value is the exit code
 *                           +8 R  oldest input byte, 0 without one
 *                           +12 R bit 0: input waits, bit 1: always 1
 *                           +16 RW status mask for IRQ 0 on CPU 0
 *   0x40001000  SMP block   +0 R  number of the reading core
 *                           +4 R  number of cores
 *                           +8 W  1 << core: pends line ipi-irq there
 *                           +12   only with ipi-ack=on: R the requests,
 *                                 W 1 << core takes one back
 *                  ipi-packet=on replaces +8/+12 with per-CPU mailboxes:
 *                  +0x10 TX, +0x20 SEND, +0x24 result, +0x28 RX status,
 *                  +0x2c take reasons, +0x30 FIFO, +0x40 POP, +0x44 mask,
 *                  +0x50 CALL, +0x60 POP, +0x64 fast, +0x68 ready,
 *                  +0x6c/+0x70 microseconds since reset (low/high),
 *                  +0x100 + (32 * destination) counters.
 *   0x40002000  lock cell   R: 1 and the cell is taken, or 0; W: frees it
 *   0x40010000  frame-irq=on: two independent 0x40-byte frame timers
 *               VSYNC to CPU 3 / IRQ 3, capture to CPU 11 / IRQ 11
 *   0x40010080  vblank=on: 0x80-byte timed display register bank
 *
 * All cores leave reset together and start through the vector table at 0:
 * the program there tells them apart. Each has its own NVIC, SysTick, MPU.
 * 모든 코어는 동시에 리셋에서 나와 주소 0의 벡터 표로
 * 시작한다. 그 자리의 프로그램이 코어를 구별한다.
 * NVIC, SysTick, MPU는 코어마다 따로 있다.
 *
 * There is no migration state: savevm and migration are not supported.
 * savevm과 마이그레이션은 지원하지 않는다.
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qemu/timer.h"
#include "qemu/error-report.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/core/clock.h"
#include "hw/core/cpu.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/sysbus.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/boot.h"
#include "chardev/char-fe.h"
#include "system/address-spaces.h"
#include "system/reset.h"
#include "system/runstate.h"
#include "system/system.h"
#include "target/arm/cpu.h"

#define KW_MAX_CORES 16
#define KW_NUM_IRQ   32
#define KW_PACKET_IRQS 240
#define KW_IPI_DEPTH 16
#define KW_FIFO_SIZE 16

#define KW_ROM_BASE      0x00000000
#define KW_ROM_SIZE      (16 * KiB)
#define KW_CODE_RAM_BASE 0x10000000
#define KW_DATA_RAM_BASE 0x20000000
#define KW_CONSOLE_BASE  0x40000000
#define KW_SMP_BASE      0x40001000
#define KW_LOCK_BASE     0x40002000
#define KW_FRAME_BASE    0x40010000
#define KW_FRAME_SIZE    0x40
#define KW_BLANK_BASE    0x40010080
#define KW_BLANK_WORDS   8
#define KW_BLANK_DEPTH   32

#define TYPE_KW_EMU_M3_MACHINE MACHINE_TYPE_NAME("kw-emu-m3")
OBJECT_DECLARE_SIMPLE_TYPE(KwEmuM3State, KW_EMU_M3_MACHINE)

enum {
    KW_IPI_OK, KW_IPI_FULL, KW_IPI_OFFLINE, KW_IPI_INVALID,
};
enum {
    KW_IPI_RESCHED = 1, KW_IPI_WAKE, KW_IPI_CALL, KW_IPI_IRQ_WORK,
};

typedef struct KwPacket {
    uint32_t word[4];
} KwPacket;

typedef struct KwMailbox {
    KwPacket tx, call, fifo[KW_IPI_DEPTH];
    uint32_t result, fast;
    bool has_call, masked, level;
    unsigned head, used;
    uint32_t accepted, merged, high_water, full, wakes, calls, assertions;
} KwMailbox;

typedef struct KwBlankCommand {
    uint32_t seq, word_ns, reg[KW_BLANK_WORDS];
} KwBlankCommand;

typedef struct KwBlankRegs {
    KwBlankCommand queue[KW_BLANK_DEPTH];
    uint32_t head, used, word_ns, tail_seq;
    uint32_t hz, permille, window_ns, request, mask;
    uint32_t shadow[KW_BLANK_WORDS], active[KW_BLANK_WORDS];
    uint32_t committed, applied, late, invalid;
    uint32_t start_ns, last_ns, worst_ns, worst_start_ns;
    int64_t epoch_ns, edge_ns;
} KwBlankRegs;

typedef struct KwFrameRegs {
    uint32_t period, remaining, pending, oldest;
    uint32_t generated, merged, next, front, repeats;
    uint32_t sample_time, sample_seq, sample_front, sample_repeats;
    int64_t deadline;
    KwBlankRegs blank;
} KwFrameRegs;

typedef struct KwFrame {
    QEMUTimer timer;
    qemu_irq irq;
    KwEmuM3State *board;
    KwFrameRegs r;
} KwFrame;

struct KwEmuM3State {
    MachineState parent_obj;

    ARMv7MState armv7m[KW_MAX_CORES];
    /*
     * A region can sit in one container only, and every core puts its own
     * PPB over what it is given: cores 1.. get an alias of the whole map.
     * 리전은 컨테이너 하나에만 들어간다. 코어마다
     * 메모리 위에 자기 PPB를 얹으므로 코어 1부터는
     * 전체 맵의 별칭을 받는다.
     */
    MemoryRegion alias[KW_MAX_CORES];
    MemoryRegion rom, code_ram, data_ram, console, smp, lock;
    Clock *cpuclk;

    CharFrontend chr;
    uint8_t fifo[KW_FIFO_SIZE];
    unsigned fifo_head, fifo_used;
    uint32_t console_mask;
    bool ended;

    uint32_t requests;
    bool taken;

    uint32_t cpu_hz, code_ram_size, data_ram_size, ipi_irq;
    bool ipi_ack, ipi_packet, frame_irq, vblank;
    bool mt_yield;
    MemoryRegion blank_mmio;
    MemoryRegion frame_mmio[2];
    KwFrame frame[2];
    uint32_t ready;
    int64_t reset_us;
    KwMailbox box[KW_MAX_CORES];
};

/*
 * The handlers below run under the BQL, so each access is one step for all
 * cores.
 * 아래 핸들러는 BQL을 잡고 실행한다. 따라서 모든
 * 코어에 대해 각 접근이 원자적이다.
 */

/*
 * Keep the line asserted until the FIFO is drained or the source is masked.
 * FIFO를 비우거나 마스킹할 때까지 IRQ를 유지한다.
 */
static uint32_t kw_console_status(KwEmuM3State *s)
{
    return s->fifo_used ? 3 : 2;
}

static void kw_console_update(KwEmuM3State *s)
{
    qemu_set_irq(qdev_get_gpio_in(DEVICE(&s->armv7m[0]), 0),
                 !!(kw_console_status(s) & s->console_mask));
}

static int kw_console_can_receive(void *opaque)
{
    KwEmuM3State *s = opaque;

    return KW_FIFO_SIZE - s->fifo_used;
}

static void kw_console_receive(void *opaque, const uint8_t *buf, int size)
{
    KwEmuM3State *s = opaque;

    while (size-- > 0 && s->fifo_used < KW_FIFO_SIZE) {
        s->fifo[(s->fifo_head + s->fifo_used++) % KW_FIFO_SIZE] = *buf++;
    }
    if (s->console_mask) {
        kw_console_update(s);
    }
}

static uint64_t kw_console_read(void *opaque, hwaddr addr, unsigned size)
{
    KwEmuM3State *s = opaque;
    uint8_t byte;

    switch (addr) {
    case 8:
        if (!s->fifo_used) {
            return 0;
        }
        byte = s->fifo[s->fifo_head];
        s->fifo_head = (s->fifo_head + 1) % KW_FIFO_SIZE;
        s->fifo_used--;
        if (!s->fifo_used && s->console_mask) {
            kw_console_update(s);
        }
        qemu_chr_fe_accept_input(&s->chr);
        return byte;
    case 12:
        return kw_console_status(s);
    case 16:
        return s->console_mask;
    default:
        return 0;
    }
}

static void kw_console_write(void *opaque, hwaddr addr, uint64_t value,
                             unsigned size)
{
    KwEmuM3State *s = opaque;
    uint8_t byte = value;

    /*
     * The cores run on for a moment after the end: nothing they do then
     * counts.
     * 종료 요청 뒤 코어가 잠시 더 한 일은 무시한다.
     */
    if (s->ended) {
        return;
    }
    if (addr == 0) {
        qemu_chr_fe_write_all(&s->chr, &byte, 1);
    } else if (addr == 16) {
        s->console_mask = value & 3;
        kw_console_update(s);
    } else if (addr == 4) {
        s->ended = true;
        fprintf(stderr, "kw-emu-m3: exit 0x%08" PRIx32 "\n", (uint32_t)value);
        qemu_system_shutdown_request_with_code(
            SHUTDOWN_CAUSE_GUEST_SHUTDOWN,
            (uint32_t)value == 0 ? 0 : byte ? byte : 1);
    }
}

/*
 * One level input per destination. The FIFO, single CALL slot and coalesced
 * requests have independent storage. Masking the FIFO cannot delay a CALL.
 * 목적지마다 레벨 입력 하나를 쓴다. FIFO, CALL 슬롯,
 * 병합 요청은 독립적이다. FIFO를 마스킹해도 CALL은
 * 전달된다.
 */
static void kw_ipi_update(KwEmuM3State *s, unsigned dst)
{
    KwMailbox *m = &s->box[dst];
    bool level = m->fast || m->has_call || (m->used && !m->masked);

    if (m->level != level) {
        m->level = level;
        m->assertions += level;
        qemu_set_irq(qdev_get_gpio_in(DEVICE(&s->armv7m[dst]),
                                      s->ipi_irq + dst), level);
    }
}

static uint32_t kw_ipi_stats(const KwMailbox *m, unsigned reg)
{
    switch (reg) {
    case 0x00:
        return m->accepted;
    case 0x04:
        return m->merged;
    case 0x08:
        return m->high_water;
    case 0x0c:
        return m->full;
    case 0x10:
        return m->used;
    case 0x14:
        return m->wakes;
    case 0x18:
        return m->calls;
    case 0x1c:
        return m->assertions;
    default:
        return 0;
    }
}

static uint32_t kw_ipi_read(KwEmuM3State *s, unsigned cpu, hwaddr addr)
{
    KwMailbox *m = &s->box[cpu];
    uint32_t fast;

    if (addr >= 0x100 && addr < 0x300) {
        return kw_ipi_stats(&s->box[(addr - 0x100) / 32], addr % 32);
    }
    switch (addr) {
    case 0x24:
        return m->result;
    case 0x28:
        return (m->fast ? 1 : 0) | (m->has_call ? 2 : 0) |
               (m->used ? 4 : 0) | (m->result ? 8 : 0);
    case 0x2c:
        /* This snapshot and the clear are a single MMIO transaction. */
        /* 한 번의 MMIO로 읽고 지운다. */
        fast = m->fast;
        m->fast = 0;
        kw_ipi_update(s, cpu);
        return fast;
    case 0x30 ... 0x3c:
        return m->used ? m->fifo[m->head].word[(addr - 0x30) / 4] : 0;
    case 0x44:
        return m->masked;
    case 0x50 ... 0x5c:
        return m->has_call ? m->call.word[(addr - 0x50) / 4] : 0;
    case 0x68:
        return s->ready;
    case 0x6c:
    case 0x70: {
        uint64_t us = qemu_clock_get_us(QEMU_CLOCK_VIRTUAL) - s->reset_us;

        return addr == 0x6c ? (uint32_t)us : us >> 32;
    }
    default:
        return 0;
    }
}

static uint32_t kw_ipi_send(KwEmuM3State *s, unsigned src, unsigned dst,
                            unsigned reasons, const KwPacket *tx)
{
    KwMailbox *m;
    KwPacket *packet = NULL;

    if (dst >= MACHINE(s)->smp.cpus) {
        return KW_IPI_INVALID;
    }
    if (!(s->ready & (1u << dst))) {
        return KW_IPI_OFFLINE;
    }
    m = &s->box[dst];
    if (tx) {
        switch (tx->word[0] & 0xff) {
        case KW_IPI_WAKE:
            if (m->used == KW_IPI_DEPTH) {
                m->full++;
                return KW_IPI_FULL;
            }
            packet = &m->fifo[(m->head + m->used) % KW_IPI_DEPTH];
            m->used++;
            m->high_water = MAX(m->used, m->high_water);
            m->wakes++;
            break;
        case KW_IPI_CALL:
            if (m->has_call) {
                m->full++;
                return KW_IPI_FULL;
            }
            packet = &m->call;
            m->has_call = true;
            m->calls++;
            break;
        case KW_IPI_RESCHED:
            reasons = 1;
            break;
        case KW_IPI_IRQ_WORK:
            reasons = tx->word[2] & 6;
            break;
        default:
            return KW_IPI_INVALID;
        }
    }
    if (packet) {
        *packet = *tx;
        /* Both endpoint IDs come from the bus transaction. */
        /* 두 코어 번호 모두 실제 버스 접근에서 가져온다. */
        packet->word[0] = (tx->word[0] & 0xff0000ffu) |
                          (src << 8) | (dst << 16);
    } else {
        if (!reasons || (reasons & ~7u)) {
            return KW_IPI_INVALID;
        }
        m->merged += m->fast != 0;
        m->fast |= reasons | (1u << (16 + src));
    }
    m->accepted++;
    kw_ipi_update(s, dst);
    return KW_IPI_OK;
}

static void kw_ipi_write(KwEmuM3State *s, unsigned cpu, hwaddr addr,
                         uint32_t value)
{
    KwMailbox *m = &s->box[cpu];

    switch (addr) {
    case 0x10 ... 0x1c:
        m->tx.word[(addr - 0x10) / 4] = value;
        return;
    case 0x20:
        m->result = kw_ipi_send(s, cpu, value, 0, &m->tx);
        return;
    case 0x40:
        if (m->used) {
            m->head = (m->head + 1) % KW_IPI_DEPTH;
            m->used--;
        }
        break;
    case 0x44:
        m->masked = value & 1;
        break;
    case 0x60:
        m->has_call = false;
        break;
    case 0x64:
        m->result = kw_ipi_send(s, cpu, value & 0xff, value >> 8, NULL);
        return;
    case 0x68:
        if (value & 1) {
            s->ready |= 1u << cpu;
        } else {
            s->ready &= ~(1u << cpu);
        }
        return;
    default:
        return;
    }
    kw_ipi_update(s, cpu);
}

static uint64_t kw_smp_read(void *opaque, hwaddr addr, unsigned size)
{
    KwEmuM3State *s = opaque;

    if (s->ipi_packet && addr >= 8) {
        return current_cpu ? kw_ipi_read(s, current_cpu->cpu_index, addr) : 0;
    }
    switch (addr) {
    case 0:
        return current_cpu ? current_cpu->cpu_index : 0;
    case 4:
        return MACHINE(s)->smp.cpus;
    case 12:
        return s->requests;
    default:
        return 0;
    }
}

static void kw_smp_write(void *opaque, hwaddr addr, uint64_t value,
                         unsigned size)
{
    KwEmuM3State *s = opaque;
    uint32_t set = value;

    if (s->ipi_packet) {
        if (current_cpu) {
            kw_ipi_write(s, current_cpu->cpu_index, addr, set);
        }
        return;
    }
    if (addr == 12) {
        s->requests &= ~set;
    } else if (addr == 8) {
        if (s->ipi_ack) {
            /* a request that is still there is not a new one */
            /* 아직 남아 있는 요청은 새 요청이 아니다 */
            set &= ~s->requests;
            s->requests |= set;
        }
        for (int i = 0; i < MACHINE(s)->smp.cpus; i++) {
            if (set >> i & 1) {
                /* the NVIC keeps the pending bit of the edge */
                /* NVIC가 에지의 대기 비트를 보관한다 */
                qemu_irq_pulse(qdev_get_gpio_in(DEVICE(&s->armv7m[i]),
                                                s->ipi_irq));
            }
        }
    }
}

static uint64_t kw_lock_read(void *opaque, hwaddr addr, unsigned size)
{
    KwEmuM3State *s = opaque;
    bool got = !s->taken;

    s->taken = true;
    return got;
}

static void kw_lock_write(void *opaque, hwaddr addr, uint64_t value,
                          unsigned size)
{
    KwEmuM3State *s = opaque;

    s->taken = false;
}

static const MemoryRegionOps kw_console_ops = {
    .read = kw_console_read,
    .write = kw_console_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static const MemoryRegionOps kw_smp_ops = {
    .read = kw_smp_read,
    .write = kw_smp_write,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static const MemoryRegionOps kw_lock_ops = {
    .read = kw_lock_read,
    .write = kw_lock_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

/*
 * Advance on the original time grid, even when an IRQ or a host vCPU is
 * late. Also update before a guest access, so a late NEXT write cannot
 * change a frame whose boundary passed before QEMU ran the callback.
 * IRQ 처리나 가상 코어가 늦어져도 원래 경계를 유지한다. MMIO 접근 전에도
 * 갱신해 늦게 제출한 버퍼가 이미 지난 경계에서 표시되지 않게 한다.
 */
static int64_t kw_blank_edge(const KwBlankRegs *b, uint32_t seq)
{
    /* Use the same origin for every edge, including non-integral periods. */
    return b->epoch_ns + DIV_ROUND_UP((int64_t)seq * NANOSECONDS_PER_SECOND,
                                      b->hz);
}

static void kw_blank_apply(KwFrameRegs *r, uint32_t seq, const uint32_t *reg,
                           uint32_t start, uint32_t end)
{
    KwBlankRegs *b = &r->blank;

    memcpy(b->active, reg, sizeof(b->active));
    b->committed = seq;
    b->applied++;
    b->last_ns = end;
    b->worst_ns = MAX(b->worst_ns, end);
    b->worst_start_ns = MAX(b->worst_start_ns, start);
    r->front = b->active[0];
    r->repeats--;
}

/*
 * A command armed before an edge runs independently of the vCPU. Its eight
 * transfers take word_ns each. Keep the old active bank until the final
 * transfer and reject the entire command if that would be outside blanking.
 * Scheduled times, including completion, are on the virtual clock grid.
 * 미리 등록한 명령은 블랭킹이 시작되면 코어와 독립적으로 동작한다. 마지막
 * 설정 쓰기 전까지 기존 화면을 유지하고 마감에 늦으면 전부 폐기한다.
 */
static void kw_frame_schedule(KwFrame *f, int64_t now)
{
    KwFrameRegs *r = &f->r;
    KwBlankRegs *b = &r->blank;

    while (b->used) {
        const KwBlankCommand *cmd = &b->queue[b->head];
        uint64_t cost = (uint64_t)KW_BLANK_WORDS * cmd->word_ns;

        if (cmd->seq > r->generated) {
            break;
        }
        if (cost < b->window_ns) {
            int64_t complete = kw_blank_edge(b, cmd->seq) + cost;

            if (now < complete) {
                timer_mod(&f->timer, complete);
                return;
            }
            kw_blank_apply(r, cmd->seq, cmd->reg, 0, cost);
        } else {
            b->late++;
        }
        b->used--;
        b->head = (b->head + 1) % KW_BLANK_DEPTH;
    }
    if (r->remaining) {
        timer_mod(&f->timer, r->deadline);
    } else {
        timer_del(&f->timer);
    }
}

static void kw_frame_advance(KwFrame *f, int64_t now)
{
    KwFrameRegs *r = &f->r;
    KwBlankRegs *b = &r->blank;
    uint32_t n;

    if (!r->remaining || now < r->deadline) {
        if (b->used && b->queue[b->head].seq <= r->generated) {
            kw_frame_schedule(f, now);
        }
        return;
    }
    if (b->hz) {
        uint64_t dt = now - b->epoch_ns;
        uint64_t due = dt / NANOSECONDS_PER_SECOND * b->hz +
            dt % NANOSECONDS_PER_SECOND * b->hz / NANOSECONDS_PER_SECOND;

        n = MIN(due - r->generated, r->remaining);
        b->edge_ns = kw_blank_edge(b, r->generated + n);
    } else {
        n = MIN((now - r->deadline) / (r->period * 1000LL) + 1,
                r->remaining);
    }
    r->generated += n;
    r->remaining -= n;
    r->repeats += n;
    if (r->next) {
        r->front = r->next;
        r->next = 0;
        r->repeats--;
    }
    if (!r->pending) {
        r->oldest = r->deadline / 1000 - f->board->reset_us;
    }
    r->merged += n - !r->pending;
    r->pending += n;
    qemu_set_irq(f->irq, 1);
    if (r->remaining) {
        if (b->hz) {
            r->deadline = kw_blank_edge(b, r->generated + 1);
        } else {
            r->deadline += (int64_t)n * r->period * 1000;
        }
    }
    kw_frame_schedule(f, now);
}

static void kw_frame_update(void *opaque)
{
    kw_frame_advance(opaque, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL));
}

static uint64_t kw_frame_read(void *opaque, hwaddr addr, unsigned size)
{
    KwFrame *f = opaque;
    KwFrameRegs *r = &f->r;
    uint32_t pending;

    kw_frame_update(f);
    switch (addr) {
    case 0x00:
        return r->period;
    case 0x04:
        return r->remaining;
    case 0x08:
        /* Acknowledge and snapshot the entire group in a single access. */
        pending = r->pending;
        if (pending) {
            r->sample_time = r->oldest;
            r->sample_seq = r->generated;
            r->sample_front = r->front;
            r->sample_repeats = r->repeats;
            r->pending = 0;
            qemu_set_irq(f->irq, 0);
        }
        return pending;
    case 0x0c:
        return r->sample_time;
    case 0x10:
        return r->sample_seq;
    case 0x14:
        return r->sample_front;
    case 0x18:
        return r->sample_repeats;
    case 0x1c:
        return r->next;
    case 0x20:
        return r->generated;
    case 0x24:
        return r->merged;
    case 0x28:
        return r->front;
    case 0x2c:
        return r->repeats;
    default:
        return 0;
    }
}

static void kw_frame_reset(KwFrame *f)
{
    timer_del(&f->timer);
    qemu_set_irq(f->irq, 0);
    memset(&f->r, 0, sizeof(f->r));
}

static void kw_frame_write(void *opaque, hwaddr addr, uint64_t value,
                           unsigned size)
{
    KwFrame *f = opaque;
    KwFrameRegs *r = &f->r;

    kw_frame_update(f);
    switch (addr) {
    case 0x00:
        if (!r->remaining && !r->pending) {
            r->period = value;
        }
        break;
    case 0x04:
        if (!value) {
            kw_frame_reset(f);
        } else if (!r->remaining && !r->pending &&
                   (r->blank.hz ? r->blank.window_ns && !r->generated
                                : r->period != 0)) {
            int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

            r->remaining = value;
            r->blank.epoch_ns = now;
            r->deadline = r->blank.hz ? kw_blank_edge(&r->blank, 1)
                                      : now + r->period * 1000LL;
            timer_mod(&f->timer, r->deadline);
        }
        break;
    case 0x1c:
        if (!r->blank.hz && !r->next && value != r->front) {
            r->next = value;
        }
        break;
    }
}

/*
 * A single BEGIN + all eight writes + COMMIT, tagged with the VSYNC
 * sequence, changes the active bank atomically. Measure at the actual MMIO
 * access, never relative to IRQ entry. Late writes cannot cross an edge.
 * VSYNC 번호로 묶은 한 세트만 한꺼번에 반영한다. IRQ 진입 시각이 아니라
 * 실제 MMIO 처리 시각으로 검사해 늦은 설정이 다음 프레임으로 넘어가지 않는다.
 */
static uint64_t kw_blank_read(void *opaque, hwaddr addr, unsigned size)
{
    KwFrame *f = opaque;
    KwBlankRegs *b = &f->r.blank;

    kw_frame_update(f);
    if (addr >= 0x34 && addr < 0x54) {
        return b->active[(addr - 0x34) / 4];
    }
    switch (addr) {
    case 0x00:
        return b->hz;
    case 0x04:
        return b->permille;
    case 0x08:
        return b->window_ns;
    case 0x30:
        return b->committed;
    case 0x54:
        return b->applied;
    case 0x58:
        return b->late;
    case 0x5c:
        return b->invalid;
    case 0x60:
        return b->last_ns;
    case 0x64:
        return b->worst_ns;
    case 0x68:
        return b->worst_start_ns;
    case 0x6c:
        return b->word_ns;
    case 0x70:
        return b->used;
    default:
        return 0;
    }
}

static void kw_blank_write(void *opaque, hwaddr addr, uint64_t value,
                           unsigned size)
{
    KwFrame *f = opaque;
    KwFrameRegs *r = &f->r;
    KwBlankRegs *b = &r->blank;
    int64_t now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);
    int64_t elapsed;

    kw_frame_advance(f, now);
    if (addr == 0 || addr == 4) {
        if (r->generated || r->pending || r->remaining || r->next || b->used) {
            return;
        }
        if (addr == 0) {
            b->hz = value >= 1 && value <= 1000 ? value : 0;
        } else {
            b->permille = value < 1000 ? value : 0;
        }
        b->window_ns = b->hz ? 1000000ULL * b->permille / b->hz : 0;
        return;
    }
    if (!b->window_ns) {
        return;
    }
    if (addr == 0x6c) {
        b->word_ns = value;
        return;
    }
    elapsed = now - b->edge_ns;
    if (addr == 0x0c) {
        b->request = value;
        b->mask = 0;
        b->start_ns = elapsed < b->window_ns && value == r->generated
                      ? elapsed : UINT32_MAX;
    } else if (addr >= 0x10 && addr < 0x30) {
        unsigned index = (addr - 0x10) / 4;

        b->shadow[index] = value;
        b->mask |= 1u << index;
    } else if (addr == 0x30 || addr == 0x70) {
        bool queue = addr == 0x70;

        if (queue ? value <= r->generated
                  : (!r->generated || elapsed >= b->window_ns ||
                     value != r->generated || b->start_ns == UINT32_MAX)) {
            b->late++;
        } else if (value != b->request || value == b->committed ||
                   b->mask != (1u << KW_BLANK_WORDS) - 1 || !b->shadow[0]) {
            b->invalid++;
        } else if (queue) {
            if (b->used == KW_BLANK_DEPTH || value <= b->tail_seq ||
                !b->word_ns || (r->generated && !r->remaining)) {
                b->invalid++;
            } else {
                unsigned tail = (b->head + b->used) % KW_BLANK_DEPTH;
                KwBlankCommand *cmd = &b->queue[tail];

                cmd->seq = value;
                cmd->word_ns = b->word_ns;
                memcpy(cmd->reg, b->shadow, sizeof(cmd->reg));
                b->tail_seq = value;
                b->used++;
            }
        } else if (b->tail_seq) {
            b->invalid++; /* No direct commit in a sequenced run. */
        } else {
            kw_blank_apply(r, value, b->shadow, b->start_ns, elapsed);
        }
        b->request = 0;
        b->mask = 0;
    }
}

static const MemoryRegionOps kw_blank_ops = {
    .read = kw_blank_read,
    .write = kw_blank_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static const MemoryRegionOps kw_frame_ops = {
    .read = kw_frame_read,
    .write = kw_frame_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static void kw_emu_m3_reset(void *opaque)
{
    KwEmuM3State *s = opaque;

    s->console_mask = 0;
    kw_console_update(s);
    if (s->ipi_packet) {
        for (int i = 0; i < MACHINE(s)->smp.cpus; i++) {
            qemu_set_irq(qdev_get_gpio_in(DEVICE(&s->armv7m[i]),
                                          s->ipi_irq + i), 0);
        }
        s->ready = 0;
        s->reset_us = qemu_clock_get_us(QEMU_CLOCK_VIRTUAL);
        memset(s->box, 0, sizeof(s->box));
    }
    if (s->frame_irq) {
        for (int i = 0; i < ARRAY_SIZE(s->frame); i++) {
            kw_frame_reset(&s->frame[i]);
        }
    }
    s->requests = 0;
    s->taken = false;
}

static void kw_make_ram(KwEmuM3State *s, MemoryRegion *mr, const char *name,
                        hwaddr base, uint32_t size)
{
    memory_region_init_ram(mr, NULL, name, size, &error_fatal);
    memory_region_add_subregion(get_system_memory(), base, mr);
}

static void kw_emu_m3_init(MachineState *machine)
{
    KwEmuM3State *s = KW_EMU_M3_MACHINE(machine);
    MemoryRegion *sysmem = get_system_memory();

    if (s->ipi_packet) {
        if (s->ipi_irq != KW_PACKET_IRQS - KW_MAX_CORES || s->ipi_ack) {
            error_report("ipi-packet=on requires ipi-irq=224 and ipi-ack=off");
            exit(1);
        }
    } else if (s->ipi_irq >= KW_NUM_IRQ) {
        error_report("ipi-irq must be below %d", KW_NUM_IRQ);
        exit(1);
    }
    if (s->frame_irq && (!s->ipi_packet || machine->smp.cpus != KW_MAX_CORES)) {
        error_report("frame-irq=on requires ipi-packet=on and 16 CPUs");
        exit(1);
    }
    if (s->vblank && !s->frame_irq) {
        error_report("vblank=on requires frame-irq=on");
        exit(1);
    }
    if (!s->cpu_hz) {
        error_report("cpu-hz must not be 0");
        exit(1);
    }
    if (!s->code_ram_size || s->code_ram_size > 256 * MiB ||
        !s->data_ram_size || s->data_ram_size > 256 * MiB) {
        error_report("code-ram-size and data-ram-size: 1 byte to 256 MB");
        exit(1);
    }

    memory_region_init_rom(&s->rom, NULL, "kw.rom", KW_ROM_SIZE, &error_fatal);
    memory_region_add_subregion(sysmem, KW_ROM_BASE, &s->rom);
    kw_make_ram(s, &s->code_ram, "kw.code-ram", KW_CODE_RAM_BASE,
                s->code_ram_size);
    kw_make_ram(s, &s->data_ram, "kw.data-ram", KW_DATA_RAM_BASE,
                s->data_ram_size);

    memory_region_init_io(&s->console, OBJECT(s), &kw_console_ops, s,
                          "kw.console", 0x14);
    memory_region_add_subregion(sysmem, KW_CONSOLE_BASE, &s->console);
    memory_region_init_io(&s->smp, OBJECT(s), &kw_smp_ops, s, "kw.smp",
                          s->ipi_packet ? 0x300 : (s->ipi_ack ? 0x10 : 0xc));
    memory_region_add_subregion(sysmem, KW_SMP_BASE, &s->smp);
    memory_region_init_io(&s->lock, OBJECT(s), &kw_lock_ops, s, "kw.lock", 4);
    memory_region_add_subregion(sysmem, KW_LOCK_BASE, &s->lock);

    if (serial_hd(0)) {
        qemu_chr_fe_init(&s->chr, serial_hd(0), &error_fatal);
        qemu_chr_fe_set_handlers(&s->chr, kw_console_can_receive,
                                 kw_console_receive, NULL, NULL, s, NULL,
                                 true);
    }

    s->cpuclk = clock_new(OBJECT(machine), "CPUCLK");
    clock_set_hz(s->cpuclk, s->cpu_hz);

    /* In the order of the cores: cpu_index is the number of the core. */
    /* 코어 순서대로 만든다. cpu_index가 곧 코어 번호다. */
    for (int i = 0; i < machine->smp.cpus; i++) {
        g_autofree char *name = g_strdup_printf("armv7m%d", i);
        MemoryRegion *view = sysmem;
        DeviceState *dev;

        if (i) {
            g_autofree char *alias = g_strdup_printf("kw.view%d", i);

            memory_region_init_alias(&s->alias[i], OBJECT(s), alias, sysmem,
                                     0, UINT64_MAX);
            view = &s->alias[i];
        }
        object_initialize_child(OBJECT(s), name, &s->armv7m[i], TYPE_ARMV7M);
        dev = DEVICE(&s->armv7m[i]);
        qdev_prop_set_uint32(dev, "num-irq",
                             s->ipi_packet ? KW_PACKET_IRQS : KW_NUM_IRQ);
        qdev_prop_set_uint8(dev, "num-prio-bits", 3);
        qdev_prop_set_string(dev, "cpu-type", machine->cpu_type);
        qdev_prop_set_bit(dev, "enable-bitband", false);
        qdev_connect_clock_in(dev, "cpuclk", s->cpuclk);
        object_property_set_link(OBJECT(dev), "memory", OBJECT(view),
                                 &error_abort);
        sysbus_realize(SYS_BUS_DEVICE(dev), &error_fatal);
        s->armv7m[i].cpu->mt_yield = s->mt_yield;
    }

    if (s->frame_irq) {
        static const unsigned line[] = { 3, 11 };
        for (int i = 0; i < ARRAY_SIZE(line); i++) {
            KwFrame *f = &s->frame[i];
            DeviceState *cpu = DEVICE(&s->armv7m[line[i]]);

            f->board = s;
            f->irq = qdev_get_gpio_in(cpu, line[i]);
            timer_init_ns(&f->timer, QEMU_CLOCK_VIRTUAL, kw_frame_update, f);
            memory_region_init_io(&s->frame_mmio[i], OBJECT(s), &kw_frame_ops,
                                  f, i ? "kw.capture" : "kw.vsync",
                                  KW_FRAME_SIZE);
            memory_region_add_subregion(sysmem, KW_FRAME_BASE + i * KW_FRAME_SIZE,
                                        &s->frame_mmio[i]);
        }
    }

    if (s->vblank) {
        memory_region_init_io(&s->blank_mmio, OBJECT(s), &kw_blank_ops,
                              &s->frame[0], "kw.vblank", 0x80);
        memory_region_add_subregion(sysmem, KW_BLANK_BASE, &s->blank_mmio);
    }
    qemu_register_reset(kw_emu_m3_reset, s);
    for (int i = 0; i < machine->smp.cpus; i++) {
        /* without a file name this only registers the reset of the core */
        /* 파일 이름이 없으면 코어의 리셋만 등록한다 */
        armv7m_load_kernel(s->armv7m[i].cpu,
                           i ? NULL : machine->kernel_filename,
                           KW_ROM_BASE, KW_ROM_SIZE);
    }
}

static bool kw_get_mt_yield(Object *obj, Error **errp)
{
    return KW_EMU_M3_MACHINE(obj)->mt_yield;
}

static void kw_set_mt_yield(Object *obj, bool value, Error **errp)
{
    KW_EMU_M3_MACHINE(obj)->mt_yield = value;
}

static bool kw_get_ipi_ack(Object *obj, Error **errp)
{
    return KW_EMU_M3_MACHINE(obj)->ipi_ack;
}

static void kw_set_ipi_ack(Object *obj, bool value, Error **errp)
{
    KW_EMU_M3_MACHINE(obj)->ipi_ack = value;
}

static bool kw_get_ipi_packet(Object *obj, Error **errp)
{
    return KW_EMU_M3_MACHINE(obj)->ipi_packet;
}

static void kw_set_ipi_packet(Object *obj, bool value, Error **errp)
{
    KW_EMU_M3_MACHINE(obj)->ipi_packet = value;
}

static bool kw_get_frame_irq(Object *obj, Error **errp)
{
    return KW_EMU_M3_MACHINE(obj)->frame_irq;
}

static void kw_set_frame_irq(Object *obj, bool value, Error **errp)
{
    KW_EMU_M3_MACHINE(obj)->frame_irq = value;
}

static bool kw_get_vblank(Object *obj, Error **errp)
{
    return KW_EMU_M3_MACHINE(obj)->vblank;
}

static void kw_set_vblank(Object *obj, bool value, Error **errp)
{
    KW_EMU_M3_MACHINE(obj)->vblank = value;
}

static void kw_emu_m3_instance_init(Object *obj)
{
    KwEmuM3State *s = KW_EMU_M3_MACHINE(obj);

    s->cpu_hz = 150000000;
    s->mt_yield = true;
    s->code_ram_size = 128 * KiB;
    s->data_ram_size = 64 * KiB;
    s->ipi_irq = 31;
    object_property_add_uint32_ptr(obj, "cpu-hz", &s->cpu_hz,
                                   OBJ_PROP_FLAG_READWRITE);
    object_property_add_uint32_ptr(obj, "code-ram-size", &s->code_ram_size,
                                   OBJ_PROP_FLAG_READWRITE);
    object_property_add_uint32_ptr(obj, "data-ram-size", &s->data_ram_size,
                                   OBJ_PROP_FLAG_READWRITE);
    object_property_add_uint32_ptr(obj, "ipi-irq", &s->ipi_irq,
                                   OBJ_PROP_FLAG_READWRITE);
}

static void kw_emu_m3_class_init(ObjectClass *oc, const void *data)
{
    static const char * const valid_cpu_types[] = {
        ARM_CPU_TYPE_NAME("cortex-m3"),
        NULL
    };
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->desc = "kw virtual chip: up to 16 Cortex-M3 cores";
    mc->init = kw_emu_m3_init;
    mc->min_cpus = 1;
    mc->default_cpus = KW_MAX_CORES;
    mc->max_cpus = KW_MAX_CORES;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m3");
    mc->valid_cpu_types = valid_cpu_types;
    mc->no_floppy = 1;
    mc->no_cdrom = 1;
    mc->no_parallel = 1;
    object_class_property_add_bool(oc, "mt-yield", kw_get_mt_yield,
                                   kw_set_mt_yield);
    object_class_property_set_description(oc, "mt-yield",
        "Honor guest YIELD hints by yielding the host thread in MTTCG");
    object_class_property_add_bool(oc, "vblank", kw_get_vblank, kw_set_vblank);
    object_class_property_set_description(oc, "vblank",
        "Timed display shadow registers at 0x40010080");
    object_class_property_add_bool(oc, "frame-irq", kw_get_frame_irq,
                                   kw_set_frame_irq);
    object_class_property_set_description(oc, "frame-irq",
        "Separate VSYNC and capture clocks on IRQ 3 and IRQ 11");
    object_class_property_add_bool(oc, "ipi-packet", kw_get_ipi_packet,
                                   kw_set_ipi_packet);
    object_class_property_set_description(oc, "ipi-packet",
        "240 external lines and mailbox IRQs 224 through 239");
    object_class_property_add_bool(oc, "ipi-ack", kw_get_ipi_ack,
                                   kw_set_ipi_ack);
    object_class_property_set_description(oc, "ipi-ack",
        "The SMP block keeps a request until its core takes it back");
}

static const TypeInfo kw_emu_m3_info = {
    .name = TYPE_KW_EMU_M3_MACHINE,
    .parent = TYPE_MACHINE,
    .instance_size = sizeof(KwEmuM3State),
    .instance_init = kw_emu_m3_instance_init,
    .class_init = kw_emu_m3_class_init,
};

static void kw_emu_m3_register_types(void)
{
    type_register_static(&kw_emu_m3_info);
}

type_init(kw_emu_m3_register_types)
