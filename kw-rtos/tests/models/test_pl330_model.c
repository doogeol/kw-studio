/* Self test of the DMA-330 model with programs written by hand from the instruction table of the manual, no driver involved:
 * every instruction, every fault, the handshake of a request interface, and every rule whose violation it reports.
 * 설명서의 명령어 표를 보고 직접 작성한 프로그램으로 DMA-330 모델을 자체 테스트한다. 드라이버 없이 모든 명령어와 결함, 요청
 * 인터페이스의 핸드셰이크, 모델이 위반을 보고하는 모든 규칙을 검사한다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include <kw/reg.h>
#include "dmadev_model.h"
#include "kw_sim_bus.h"
#include "pl330_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DMA     0x4000u
#define DEV     0x1000u
#define RX      5u                              /* request interfaces of the peripheral / 주변 장치의 요청 인터페이스 */
#define TX      6u
#define IRQ0    20u
#define ABORT   40u
static struct pl330_model m;
static struct dmadev_model dev;
static KW_DMA_BUF(code, 256);
static KW_DMA_BUF(from, 512);
static KW_DMA_BUF(to, 512);
static uint32_t code_bus, src, dst;

static void world(uint32_t cr0, uint32_t crd, uint32_t rev)
{
    static const struct kw_sim_region regions[2] = {
        { DMA, PL330M_SIZE, &pl330_model_ops, &m, "dma" }, { DEV, DMADEV_SIZE, &dmadev_model_ops, &dev, "dev" },
    };
    const struct kw_sim_model_cfg cfg = { .irq = { IRQ0, ABORT }, .param = { cr0, crd, rev, 0u } };
    const struct kw_sim_model_cfg dev_cfg = { .irq = { 5u }, .param = { 4u, 16u, 4u, 2u * RX, 2u * TX } };
    uint32_t i;

    kw_sim_bus_reset();
    pl330_model_init(&m, &kw_sim_host_env, &cfg);
    dmadev_model_init(&dev, &kw_sim_host_env, &dev_cfg);
    CHECK(kw_sim_bus_map(&regions[0]) == KW_OK && kw_sim_bus_map(&regions[1]) == KW_OK);
    for (i = 0; i < sizeof from; i++)
        from[i] = (uint8_t)(i * 7u + 1u);
    memset(to, 0xEE, sizeof to);
    CHECK(kw_dma_map(code, sizeof code, KW_DMA_TO_DEVICE, &code_bus) == KW_OK);
    CHECK(kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &src) == KW_OK);
    CHECK(kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
    m.dbg_delay = 0u;
    m.free_form = 1u;
}
#define WORLD() world(PL330M_CR0(8u, 8u, 16u, 0u), PL330M_CRD(32u, 4u), 3u)

static void end_world(void)
{
    kw_dma_unmap(code, sizeof code, KW_DMA_TO_DEVICE, code_bus);
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, src);
    kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, dst);
    CHECK(kw_sim_violations == 0u);
}

static uint32_t reg(uint32_t off) { return kw_reg_read32(DMA + off); }
static void set(uint32_t off, uint32_t v) { kw_reg_write32(DMA + off, v); }
static uint32_t state(uint32_t n) { return reg(0x100u + 8u * n) & 15u; }
static void ticks(uint32_t n) { while (n-- != 0u) kw_sim_time_advance(1u); }

/* 1: exactly one violation since the last look.
 * 마지막 확인 이후 위반이 정확히 하나면 1이다. */
static int one_violation(void)
{
    uint32_t n = kw_sim_violations;

    kw_sim_violations = 0u;
    return n == 1u;
}

static void debug(uint32_t inst0, uint32_t inst1)
{
    set(0xD08u, inst0);
    set(0xD0Cu, inst1);
    set(0xD04u, 0u);
}
static void go(uint32_t n, uint32_t at) { debug(n << 24 | 0x00A00000u, code_bus + at); }
static void kill(uint32_t n) { debug(0x00010001u | n << 8, 0u); }

/* Writes a program: bytes, and 32-bit operands of DMAMOV as MOV(register, value).
 * 바이트로 프로그램을 작성한다. DMAMOV의 32비트 피연산자는 MOV(register, value)로 쓴다. */
static uint32_t put_at;
static void put(const uint8_t *p, uint32_t len)
{
    kw_dma_sync_for_cpu(code_bus, sizeof code, KW_DMA_TO_DEVICE);
    memcpy(code + put_at, p, len);
    put_at += len;
    kw_dma_sync_for_device(code_bus, sizeof code, KW_DMA_TO_DEVICE);
}
static void mov(uint32_t rd, uint32_t v)
{
    put((const uint8_t[6]){ 0xBC, (uint8_t)rd, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }, 6u);
}
#define PUT(...) put((const uint8_t[]){ __VA_ARGS__ }, sizeof((const uint8_t[]){ __VA_ARGS__ }))
enum { SAR, CCR, DAR };
static uint32_t ccr(uint32_t beats, uint32_t size, uint32_t sinc, uint32_t dinc)
{
    return (beats - 1u) << 4 | (beats - 1u) << 18 | size << 1 | size << 15 | sinc | dinc << 14 | 0x00400100u;
}

/* The program behind the addresses and the CCR, on channel 0, for some ticks.
 * 주소와 CCR 설정 뒤의 프로그램을 채널 0에서 몇 틱 동안 실행한다. */
#define RUN(c, ...) (put_at = 0u, mov(SAR, src), mov(DAR, dst), mov(CCR, c), PUT(__VA_ARGS__), go(0u, 0u), ticks(20u))

static void test_registers(void)
{
    uint32_t n;

    WORLD();
    CHECK(reg(0xE00u) == 0x001E7071u && reg(0xE14u) == 0x01FF7F72u);
    CHECK(reg(0xFE0u) == 0x30u && reg(0xFE4u) == 0x13u && reg(0xFE8u) == 0x34u && reg(0xFECu) == 0u);
    CHECK(reg(0xFF0u) == 0x0Du && reg(0xFF4u) == 0xF0u && reg(0xFF8u) == 0x05u && reg(0xFFCu) == 0xB1u);
    for (n = 0; n < 8u; n++)
        CHECK(reg(0x100u + 8u * n) == 0u && reg(0x408u + 0x20u * n) == 0x00800200u && reg(0x040u + 4u * n) == 0u);
    CHECK(reg(0x000u) == 0u && reg(0x030u) == 0u && reg(0x034u) == 0u && reg(0xE80u) == 0u);
    set(0x020u, 0x8001u);
    CHECK(reg(0x020u) == 0x8001u && kw_sim_violations == 0u);
    /* what the manual forbids
     * 설명서가 금지하는 동작 */
    set(0x020u, 0x10000u);                              /* event 16 / 이벤트 16 */
    CHECK(one_violation() && reg(0x020u) == 0u);
    set(0x02Cu, 1u);                                    /* INTCLR without INTEN / INTEN 없이 INTCLR 사용 */
    CHECK(one_violation());
    (void)reg(0x02Cu);                                  /* write-only registers / 쓰기 전용 레지스터 */
    CHECK(one_violation());
    (void)reg(0xD04u);
    CHECK(one_violation());
    (void)reg(0x418u);                                  /* reserved / 예약됨 */
    CHECK(one_violation());
    set(0xE00u, 0u);                                    /* read-only / 읽기 전용 */
    CHECK(one_violation());
    (void)kw_reg_read8(DMA + 0xFE0u);
    CHECK(one_violation());
    set(0xD04u, 1u);                                    /* reserved command / 예약된 명령 */
    CHECK(one_violation());
    end_world();
    world(PL330M_CR0(2u, 0u, 1u, 1u), PL330M_CRD(4u, 8u), 1u);
    CHECK(reg(0xE00u) == 0x14u && (reg(0xE14u) & 0x3FF00007u) == 0x00300003u && reg(0xFE8u) == 0x14u && reg(0x000u) == 0x200u);
    (void)reg(0x110u);                                  /* channel 2 of 2 / 채널이 2개인데 채널 2를 지정한다. */
    CHECK(one_violation());
    end_world();
}

static void test_copy(void)
{
    WORLD();
    /* 2 x 3 runs of a burst of 4 words, then one of 2 words with a CCR of its own
     * 4워드 버스트를 2 × 3회 실행한 뒤 별도 CCR로 2워드 버스트를 한 번 실행한다. */
    put_at = 0u;
    mov(SAR, src); mov(DAR, dst); mov(CCR, ccr(4u, 2u, 1u, 1u));
    PUT(0x20, 1, 0x22, 2, 0x04, 0x08, 0x3C, 2, 0x38, 6);
    mov(CCR, ccr(2u, 2u, 1u, 1u));
    PUT(0x04, 0x12, 0x08, 0x13, 0x34, 3u << 3, 0x00);
    set(0x020u, 0xFFu);
    go(0u, 0u);
    CHECK(state(0u) == PL330M_EXECUTING && reg(0x104u) == code_bus && m.loads == 0u);
    ticks(1u);
    CHECK(m.loads == 7u && m.stores == 7u && state(0u) == PL330M_COMPLETING && kw_sim_irq_level(IRQ0 + 3u) == 1);
    CHECK(reg(0x400u) == src + 104u && reg(0x404u) == dst + 104u);
    ticks(1u);
    CHECK(state(0u) == PL330M_STOPPED && reg(0x104u) == 0u && reg(0x404u) == dst + 104u);
    CHECK(reg(0x024u) == 8u && reg(0x028u) == 8u && kw_sim_irq_level(IRQ0) == 0);
    set(0x02Cu, 8u);
    CHECK(reg(0x024u) == 0u && kw_sim_irq_level(IRQ0 + 3u) == 0);
    /* no address advances, 0 for zeros, additions, the forever loop that a last request would end
     * 주소 고정, 0 채우기, 덧셈, 마지막 요청이 오면 끝나는 무한 루프 */
    RUN(ccr(2u, 1u, 0u, 1u), 0x04, 0x08, 0x54, 0x10, 0x00, 0x56, 0x04, 0x00, 0x04, 0x08, 0x5C, 0xF0, 0xFF, 0x5E, 0xFC, 0xFF, 0x0C,
        0x18, 0x2C, 1);
    CHECK(reg(0x400u) == src && reg(0x404u) == dst + 12u - 4u + 4u && state(0u) == PL330M_EXECUTING && kw_sim_violations == 0u);
    kill(0u);
    ticks(1u);
    CHECK(state(0u) == PL330M_STOPPED);
    end_world();
    CHECK(memcmp(to, from, 2u) == 0 && memcmp(to + 2, from, 2u) == 0 && memcmp(to + 16, from + 16, 88u) == 0);
    CHECK(to[8] == 0u && to[9] == 0u && to[11] == 0u && to[12] == from[12] && to[104] == 0xEEu);
}

/* A store is counted by the address register before its write reaches the bus; a kill drops what still waits.
 * 저장 명령의 쓰기가 버스에 도달하기 전에 주소 레지스터가 먼저 갱신된다. 강제 종료하면 아직 대기 중인 쓰기를 버린다. */
static void test_queue(void)
{
    WORLD();
    m.slow = 1u;                                        /* one write per tick / 틱당 쓰기 한 번 */
    put_at = 0u;
    mov(SAR, src); mov(DAR, dst); mov(CCR, ccr(1u, 2u, 1u, 1u));
    PUT(0x04, 0x08, 0x04, 0x08, 0x04, 0x08, 0x13, 0x34, 0x00, 0x00);
    go(0u, 0u);
    ticks(1u);
    CHECK(reg(0x404u) == dst + 12u && m.queued == 3u && state(0u) == PL330M_BARRIER && reg(0x024u) == 0u);
    ticks(2u);
    CHECK(m.queued == 1u && state(0u) == PL330M_BARRIER && reg(0x024u) == 0u);
    kill(0u);
    CHECK(m.dropped == 1u && m.queued == 0u);
    ticks(1u);
    CHECK(state(0u) == PL330M_STOPPED && reg(0x404u) == dst + 12u && reg(0x024u) == 0u);
    go(0u, 0u);                                         /* undisturbed: the event comes behind the last write
                                                         * 방해가 없으면 마지막 쓰기 뒤에 이벤트가 온다. */
    ticks(3u);
    CHECK(reg(0x024u) == 0u);
    ticks(2u);
    CHECK(reg(0x024u) == 1u && state(0u) == PL330M_STOPPED && m.queued == 0u);
    put_at = 0u;                                        /* 32 stores: the thread waits in front of a full queue
                                                         * 저장 명령 32개를 보낸다. 큐가 가득 차면 스레드가 앞에서 기다린다. */
    mov(SAR, src); mov(DAR, dst + 64u); mov(CCR, ccr(1u, 2u, 1u, 1u));
    PUT(0x20, 31, 0x04, 0x08, 0x38, 2, 0x13, 0x00);
    go(0u, 0u);
    ticks(1u);
    CHECK(m.queued == 16u && state(0u) == PL330M_EXECUTING);
    ticks(40u);
    CHECK(state(0u) == PL330M_STOPPED && m.queued == 0u && m.stores == 3u + 3u + 32u);
    /* the error of a write stops the thread wherever it is by then
     * 쓰기 오류가 나면 스레드가 그때 어디에 있든 멈춘다. */
    put_at = 0u;
    mov(SAR, src); mov(DAR, dst + 512u); mov(CCR, ccr(1u, 2u, 1u, 1u)); PUT(0x04, 0x08, 0x18, 0x18, 0x13, 0x00);
    go(0u, 0u); ticks(3u);
    CHECK(reg(0x040u) == PL330M_F_WRITE && one_violation() && reg(0x104u) == code_bus + 18u + 4u);
    kill(0u); ticks(1u);
    /* beats for a fixed address that are narrower than the bus take a line each, others are packed
     * 고정 주소에서 버스보다 폭이 좁은 beat는 각각 라인 하나를 쓰고 나머지는 묶어 넣는다. */
    m.slow = 0u;
    m.mfifo_lines = 4u;
    RUN(ccr(8u, 0u, 1u, 1u), 0x04, 0x08, 0x00);
    CHECK(state(0u) == PL330M_STOPPED && m.max_lines == 2u);
    RUN(ccr(4u, 0u, 1u, 0u), 0x04, 0x08, 0x00);
    CHECK(state(0u) == PL330M_STOPPED && m.max_lines == 4u);
    RUN(ccr(8u, 0u, 1u, 0u), 0x04, 0x08, 0x00);
    CHECK(reg(0x040u) == PL330M_F_MFIFO);
    kill(0u); ticks(1u);
    end_world();
    CHECK(memcmp(to + 4, from + 4, 8u) == 0 && memcmp(to + 64, from, 128u) == 0 && to[192] == 0xEEu);
}

static void test_faults(void)
{
    static const struct { uint8_t p[4]; uint32_t type; } bad[] = {
        { { 0x02 }, PL330M_F_UNDEF }, { { 0xFF }, PL330M_F_UNDEF }, { { 0x01 }, PL330M_F_UNDEF }, { { 0xA0 }, PL330M_F_UNDEF },
        { { 0x06 }, PL330M_F_UNDEF }, { { 0x0A }, PL330M_F_UNDEF }, { { 0x08 }, PL330M_F_STORE },
        { { 0x3A, 2 }, PL330M_F_OPERAND }, { { 0x28, 2 }, PL330M_F_OPERAND }, { { 0x34, 16u << 3 }, PL330M_F_OPERAND },
        { { 0x36, 16u << 3 }, PL330M_F_OPERAND }, { { 0x30, 8u << 3 }, PL330M_F_OPERAND }, { { 0x35, 1 }, PL330M_F_OPERAND },
        { { 0xBC, 3, 0, 0 }, PL330M_F_OPERAND },
    };
    uint32_t i;

    WORLD();
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        RUN(ccr(1u, 2u, 1u, 1u), bad[i].p[0], bad[i].p[1], bad[i].p[2], bad[i].p[3], 0, 0);
        CHECK(state(0u) == PL330M_FAULTING && reg(0x040u) == bad[i].type && reg(0x034u) == 1u && reg(0x104u) == code_bus + 18u);
        CHECK(kw_sim_irq_level(ABORT) == 1);
        kill(0u);
        CHECK(state(0u) == PL330M_KILLING && kw_sim_irq_level(ABORT) == 0 && reg(0x034u) == 0u && reg(0x040u) == 0u);
        ticks(1u);
        CHECK(state(0u) == PL330M_STOPPED);
    }
    /* a beat wider than the bus; more than the MFIFO holds; a bus error on either side
     * 버스보다 넓은 beat, MFIFO 용량 초과, 어느 한쪽의 버스 오류 */
    RUN(ccr(1u, 3u, 1u, 1u), 0x00);
    CHECK(reg(0x040u) == PL330M_F_OPERAND);
    kill(0u); ticks(1u);
    m.mfifo_lines = 4u;
    m.keep_ftr = 1u;
    RUN(ccr(8u, 2u, 1u, 1u), 0x04, 0x08, 0x00);
    CHECK(reg(0x040u) == PL330M_F_MFIFO && m.loads == 0u);
    kill(0u); ticks(1u);
    CHECK(reg(0x040u) == PL330M_F_MFIFO);               /* the other way that hardware may do it
                                                         * 하드웨어에서 가능한 다른 방식 */
    CHECK(kw_sim_violations == 0u);
    put_at = 0u;
    mov(SAR, src + 512u); mov(DAR, dst); mov(CCR, ccr(1u, 2u, 1u, 1u)); PUT(0x04, 0x08, 0x00);
    go(0u, 0u); ticks(3u);
    CHECK(reg(0x040u) == PL330M_F_READ && one_violation());     /* the bus objects as well / 버스도 위반을 보고한다. */
    kill(0u); ticks(1u);
    put_at = 0u;
    mov(SAR, src); mov(DAR, dst + 512u); mov(CCR, ccr(1u, 2u, 1u, 1u)); PUT(0x04, 0x08, 0x00);
    go(0u, 0u); ticks(3u);
    CHECK(reg(0x040u) == PL330M_F_WRITE && one_violation() && reg(0x404u) == dst + 516u);     /* the thread had gone on
         * 스레드는 이미 다음으로 진행했다. */
    kill(0u); ticks(1u);
    go(0u, 0x1000u); ticks(2u);                         /* no memory there / 이 주소에는 메모리가 없다. */
    CHECK(reg(0x040u) == PL330M_F_FETCH && one_violation());
    kill(0u); ticks(1u);
    /* the manager: a channel that is not built in
     * 관리자가 하드웨어에 없는 채널을 지정한다. */
    m.nchan = 4u;
    go(5u, 0u);
    CHECK(reg(0x030u) == 1u && reg(0x038u) == (PL330M_F_OPERAND | PL330M_F_DEBUG) && kw_sim_irq_level(ABORT) == 1);
    RUN(ccr(1u, 2u, 1u, 1u), 0x00);
    CHECK(state(0u) == PL330M_STOPPED && reg(0x030u) == 1u);    /* it takes nothing but a DMAKILL / DMAKILL만 받아들인다. */
    debug(0x00010000u, 0u);
    CHECK(reg(0x030u) == 0u && kw_sim_irq_level(ABORT) == 0);
    end_world();
}

static void test_security(void)
{
    world(PL330M_CR0(8u, 8u, 16u, 1u), PL330M_CRD(32u, 4u), 3u);
    go(0u, 0u);                                         /* a secure channel / 보안 채널 */
    CHECK(reg(0x030u) == 1u && reg(0x038u) == (PL330M_F_GO | PL330M_F_DEBUG));
    debug(0x00010000u, 0u);
#define RUN_NS(c, ...) (put_at = 0u, mov(CCR, c), PUT(__VA_ARGS__), debug(0x00A20000u, code_bus), ticks(3u))
    RUN_NS(ccr(1u, 2u, 1u, 1u) | 0x200u, 0x00);         /* one side non-secure, the other one not
                                                         * 한쪽은 비보안이고 다른 쪽은 보안이다. */
    CHECK(reg(0x040u) == PL330M_F_RDWR && (reg(0x100u) >> 21 & 1u) == 1u);
    kill(0u); ticks(1u);
    m.cr3 = ~2u;
    m.cr4 = ~4u;
    RUN_NS(ccr(1u, 2u, 1u, 1u) | 0x00800200u, 0x34, 1u << 3, 0x00);
    CHECK(reg(0x040u) == PL330M_F_EVENT);
    kill(0u); ticks(1u);
    RUN_NS(ccr(1u, 2u, 1u, 1u) | 0x00800200u, 0x35, 2u << 3, 0x00);
    CHECK(reg(0x040u) == PL330M_F_PERIPH);
    kill(0u); ticks(1u);
    CHECK(reg(0xE0Cu) == 0xFFFDu && reg(0xE10u) == 0xFBu);
    end_world();
}

/* Events: one that nobody waits for stays, one that is awaited is gone at once, an interrupt is no event.
 * 이벤트를 기다리는 쪽이 없으면 남아 있고 있으면 바로 사라진다. 인터럽트는 이벤트가 아니다. */
static void test_events(void)
{
    WORLD();
    RUN(ccr(1u, 2u, 1u, 1u), 0x36, 4u << 3 | 2u, 0x34, 5u << 3, 0x00);
    CHECK(state(0u) == PL330M_WAIT_EVENT && (reg(0x100u) >> 4 & 31u) == 4u && reg(0x024u) == 0u);
    debug(4u << 3 << 24 | 0x00340000u, 0u);             /* DMASEV 4 of the manager / 관리자의 DMASEV 4 명령 */
    CHECK(state(0u) == PL330M_EXECUTING && reg(0x024u) == 0u);
    ticks(3u);
    CHECK(state(0u) == PL330M_STOPPED && reg(0x024u) == 0x20u && reg(0x028u) == 0u && kw_sim_irq_level(IRQ0 + 5u) == 0);
    RUN(ccr(1u, 2u, 1u, 1u), 0x36, 5u << 3, 0x00);
    CHECK(state(0u) == PL330M_STOPPED && reg(0x024u) == 0u);
    debug(5u << 3 << 24 | 0x00340000u, 0u);
    set(0x020u, 0x20u);                                 /* the worst that hardware may do: a stale event becomes an interrupt
                                                         * 하드웨어에서 가능한 최악의 경우로 오래된 이벤트가 인터럽트로 바뀐다. */
    CHECK(kw_sim_irq_level(IRQ0 + 5u) == 1 && reg(0x028u) == 0x20u);
    set(0x02Cu, 0x20u);
    CHECK(kw_sim_irq_level(IRQ0 + 5u) == 0);
    end_world();
}

/* The handshake: a request is taken once, and the next one only behind its acknowledge.
 * 핸드셰이크에서 요청은 한 번만 받는다. 다음 요청은 앞 요청의 확인 응답 뒤에만 받는다. */
static void test_requests(void)
{
    static const uint8_t data[64] = { 1, 2, 3, 4, 5, 6, 7, 8 };

    WORLD();
    dmadev_requests(&dev, 1, 0);
#define RECEIVE(units, ...) (put_at = 0u, mov(SAR, DEV), mov(DAR, dst), mov(CCR, ccr(units, 2u, 0u, 1u)), PUT(__VA_ARGS__), \
                             go(0u, 0u), ticks(20u))
    /* single requests: one unit each, and the thread waits for the third one
     * 단일 요청마다 한 단위씩 처리하고 스레드는 세 번째 요청을 기다린다. */
    CHECK(dmadev_feed(&dev, data, 2u) == 2u);
    RECEIVE(1u, 0x35, RX << 3, 0x20, 3, 0x30, RX << 3, 0x25, RX << 3, 0x09, 0x38, 5, 0x00);
    CHECK(state(0u) == PL330M_WAIT_PERIPH && (reg(0x100u) >> 4 & 0x3FFu) == RX && m.stores == 2u && kw_sim_violations == 0u);
    CHECK(dmadev_feed(&dev, data, 2u) == 2u);
    ticks(3u);
    CHECK(state(0u) == PL330M_STOPPED && m.stores == 4u && kw_sim_violations == 0u);
    /* burst requests of 4 units; what is less than a burst does not count, and its single requests are dropped
     * 4단위 버스트 요청이다. 한 버스트보다 적은 양은 인정하지 않으며 해당 단일 요청도 버린다. */
    CHECK(dmadev_feed(&dev, data, 7u) == 7u);
    RECEIVE(4u, 0x20, 1, 0x32, RX << 3, 0x27, RX << 3, 0x0B, 0x38, 5, 0x00);
    CHECK(state(0u) == PL330M_WAIT_PERIPH && (reg(0x100u) & 0xC000u) == 0x4000u && m.stores == 5u);
    CHECK(dmadev_feed(&dev, data, 1u) == 1u);
    ticks(3u);
    CHECK(state(0u) == PL330M_STOPPED && m.stores == 6u && kw_sim_violations == 0u);
    /* as the peripheral wants it: a burst, then a single one
     * 주변 장치가 원하는 순서대로 버스트 요청 뒤에 단일 요청이 온다. */
    CHECK(dmadev_feed(&dev, data, 5u) == 5u);
    RECEIVE(4u, 0x20, 1, 0x31, RX << 3, 0x27, RX << 3, 0x0B, 0x25, RX << 3, 0x09, 0x38, 8, 0x00);
    CHECK(state(0u) == PL330M_STOPPED && m.stores == 8u && dev.rx.fill == 0u && kw_sim_violations == 0u);
    /* DMAWFP single passes at a burst request and leaves it: nothing paces the loop any more
     * DMAWFP single은 버스트 요청을 만나면 통과하면서 요청을 남겨 두므로 더 이상 루프가 요청에 맞춰 진행되지 않는다. */
    CHECK(dmadev_feed(&dev, data, 4u) == 4u);
    RECEIVE(1u, 0x20, 5, 0x30, RX << 3, 0x25, RX << 3, 0x09, 0x38, 5, 0x00);
    CHECK(state(0u) == PL330M_STOPPED && dmadev_count(&dev, DMADEV_UNPACED) == 2u && kw_sim_violations == 2u);
    kw_sim_violations = 0u;
    CHECK(m.iface[RX].req == PL330M_BURST);
    /* a kill between the request and its acknowledge: the interface waits for that, until a DMAFLUSHP
     * 요청과 확인 응답 사이에 강제 종료한다. 인터페이스는 DMAFLUSHP가 올 때까지 그 응답을 기다린다. */
    m.iface[RX].req = PL330M_NONE;
    CHECK(dmadev_feed(&dev, data, 1u) == 1u);
    m.step = 1u;
    put_at = 0u;
    mov(SAR, DEV); mov(DAR, dst); mov(CCR, ccr(1u, 2u, 0u, 1u)); PUT(0x30, RX << 3, 0x25, RX << 3, 0x09, 0x00);
    go(0u, 0u);
    ticks(4u);
    CHECK(reg(0x104u) == code_bus + 20u && m.iface[RX].ack == PL330M_SINGLE);
    kill(0u); ticks(1u);
    m.step = 64u;
    RECEIVE(1u, 0x30, RX << 3, 0x25, RX << 3, 0x09, 0x00);
    CHECK(state(0u) == PL330M_WAIT_PERIPH);
    kill(0u); ticks(1u);
    RECEIVE(1u, 0x35, RX << 3, 0x30, RX << 3, 0x25, RX << 3, 0x09, 0x00);
    CHECK(state(0u) == PL330M_STOPPED && dev.rx.fill == 0u && kw_sim_violations == 0u);
    /* an interface that does not answer the flush
     * 플러시에 응답하지 않는 인터페이스 */
    m.no_flush_ack = 1u;
    CHECK(dmadev_feed(&dev, data, 1u) == 1u);
    RECEIVE(1u, 0x35, RX << 3, 0x30, RX << 3, 0x25, RX << 3, 0x09, 0x00);
    CHECK(state(0u) == PL330M_WAIT_PERIPH);
    kill(0u); ticks(1u);
    /* the other direction
     * 반대 방향 */
    dmadev_requests(&dev, 0, 1);
    RUN(ccr(4u, 2u, 1u, 0u), 0xBC, 2, DEV & 0xFFu, DEV >> 8, 0, 0, 0x20, 4, 0x32, TX << 3, 0x07, 0x2B, TX << 3, 0x38, 5, 0x00);
    CHECK(state(0u) == PL330M_WAIT_PERIPH && dev.tx.fill == 16u && dev.tx.unit[1] == (from[4] | (uint32_t)from[5] << 8 |
          (uint32_t)from[6] << 16 | (uint32_t)from[7] << 24) && kw_sim_violations == 0u);
    kill(0u); ticks(1u);
    end_world();
}

/* The debug interface, and what this project asks of programs.
 * 디버그 인터페이스와 이 프로젝트가 프로그램에 요구하는 조건 */
static void test_rules(void)
{
    WORLD();
    m.dbg_delay = 2u;
    put_at = 0u;
    PUT(0x18, 0x2C, 1);
    go(0u, 0u);
    CHECK(reg(0xD00u) == 1u && state(0u) == PL330M_STOPPED);
    set(0xD08u, 0u);
    CHECK(one_violation());
    ticks(1u);
    CHECK(reg(0xD00u) == 1u);
    ticks(1u);
    CHECK(reg(0xD00u) == 0u && state(0u) == PL330M_EXECUTING);
    m.dbg_delay = 0u;
    go(0u, 0u);                                         /* it runs already / 이미 실행 중이다. */
    CHECK(one_violation());
    ticks(1u);
    put_at = 1u;
    PUT(0x2C, 0);                                       /* rewritten while it runs / 실행 중에 다시 썼다. */
    ticks(1u);
    CHECK(one_violation());
    m.kill_delay = PL330M_FOREVER;
    kill(0u);
    ticks(100u);
    CHECK(state(0u) == PL330M_KILLING);
    pl330_stuck(&m, 0);
    ticks(1u);
    CHECK(state(0u) == PL330M_STOPPED);
    /* the shape of the programs
     * 프로그램 형식 */
    m.free_form = 0u;
    put_at = 0u;
    PUT(0x00);
    go(0u, 0u); ticks(2u);
    CHECK(state(0u) == PL330M_STOPPED && kw_sim_violations == 0u);
    put_at = 0u;
    mov(DAR, 0u); mov(SAR, src); mov(DAR, dst); mov(CCR, ccr(4u, 2u, 1u, 1u)); PUT(0x04, 0x08, 0x13, 0x34, 0, 0x00);
    go(0u, 0u); ticks(2u);
    CHECK(state(0u) == PL330M_STOPPED && kw_sim_violations == 0u);
    go(1u, 0u); ticks(2u);                              /* the event of another channel / 다른 채널의 이벤트 */
    CHECK(one_violation());
    go(0u, 6u); ticks(2u);                              /* without the write to DAR in front / 앞에서 DAR에 쓰지 않은 경우 */
    CHECK(one_violation());
    put_at = 24u;
    PUT(0x04, 0x04, 0x08, 0x08, 0x34, 0, 0x00);         /* two bursts in the MFIFO; no DMAWMB in front of the event
                                                         * MFIFO에 버스트 두 개가 남아 있고 이벤트 앞에 DMAWMB가 없다. */
    go(0u, 0u); ticks(2u);
    CHECK(kw_sim_violations == 2u);
    kw_sim_violations = 0u;
    /* the budget of the tests
     * 테스트의 허용량 */
    put_at = 24u;
    PUT(0x20, 3, 0x04, 0x08, 0x38, 2, 0x13, 0x34, 0, 0x00);
    pl330_budget(&m, 9u);
    m.loads = 0u;
    go(0u, 0u); ticks(5u);
    CHECK(m.loads == 2u && reg(0x404u) == dst + 32u);
    pl330_budget(&m, 0u);
    ticks(5u);
    pl330_budget(&m, PL330M_FOREVER);
    ticks(2u);
    CHECK(m.loads == 4u && state(0u) == PL330M_STOPPED);
    end_world();
}

int main(void)
{
    test_registers();
    test_copy();
    test_queue();
    test_faults();
    test_security();
    test_events();
    test_requests();
    test_rules();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
