/* Self test of the model of the DMA-250. A driver test trusts it to see a mistake: here every mistake is made, by register
 * writes without a driver.
 * DMA-250 모델의 자체 테스트다. 드라이버 테스트는 모델이 실수를 찾아낼 것으로 기대한다. 여기서는 드라이버 없이 레지스터에 직접
 * 써서 모든 실수를 재현한다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include <kw/reg.h>
#include "dma250_model.h"
#include "dmadev_model.h"
#include "kw_sim_bus.h"
#include "ram_model.h"

static int checks, failures;
#define CHECK(c) \
    do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s [%s]\n", __FILE__, __LINE__, #c, kw_sim_last_violation()); } } while (0)

#define DMA     0x20000u
#define DEV     0x3000u
#define CONTEXT 0x28000u
#define UNIT(r) (DMA + (r))
#define CH(n, r) (DMA + 0x1000u + 0x100u * (n) + (r))
#define COMBINED 9u
#define LINES    10u                    /* of channel 0 / 채널 0의 값 */

static struct dma250_model dma;
static struct dmadev_model dev;
static struct ram_model context;
static uint8_t from[1024] __attribute__((aligned(32))), to[1024] __attribute__((aligned(32)));
static uint32_t from_bus, to_bus;

/* param[2], param[5] and param[7] of the model are the arguments. Channels: 4, bus of 32 bits, FIFO of 2.
 * 모델의 param[2], param[5], param[7]을 인자로 받는다. 채널 4개, 32비트 버스, 깊이 2인 FIFO를 쓴다. */
static void world(uint32_t ntrig, uint32_t tied, uint32_t boot)
{
    static const struct kw_sim_region regions[3] = {
        { DMA, DMA250_MODEL_SIZE, &dma250_model_ops, &dma, "dma" },
        { DEV, DMADEV_SIZE, &dmadev_model_ops, &dev, "dev" },
        { CONTEXT, RAM_MODEL_SIZE, &ram_model_ops, &context, "context" },
    };
    const struct kw_sim_model_cfg cfg = { .irq = { COMBINED, LINES }, .param = { 4u, 2u, ntrig, 0u, 16u, tied, 2u, boot } };
    const struct kw_sim_model_cfg dev_cfg = { .irq = { 5u }, .param = { 4u, 16u, 4u, 16u + 4u, 16u + 6u } };    /* channel 1
         * 채널 1 */
    const struct kw_sim_model_cfg ram_cfg = { .param = { 0x5Au } };
    uint32_t i;

    kw_sim_bus_reset();
    kw_sim_violations = 0u;
    dma250_model_init(&dma, &kw_sim_host_env, &cfg);
    dmadev_model_init(&dev, &kw_sim_host_env, &dev_cfg);
    ram_model_init(&context, &kw_sim_host_env, &ram_cfg);
    for (i = 0; i < 3u; i++)
        CHECK(kw_sim_bus_map(&regions[i]) == KW_OK);
    for (i = 0; i < sizeof from; i++)
        from[i] = (uint8_t)(i * 5u + (i >> 8) + 1u);
    memset(to, 0xEE, sizeof to);
    CHECK(kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &from_bus) == KW_OK);
    CHECK(kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &to_bus) == KW_OK);
}

static void look(void)                  /* the CPU sees what has arrived / CPU에서 도착한 내용이 보인다. */
{
    kw_dma_sync_for_cpu(to_bus, sizeof to, KW_DMA_FROM_DEVICE);
}

/* 1: at least one violation since the last look.
 * 마지막 확인 이후 위반이 하나라도 있으면 1이다. */
static int violated(void)
{
    uint32_t n = kw_sim_violations;

    kw_sim_violations = 0u;
    return n != 0u;
}

/* A command for n units of 4 bytes, with DONE and error interrupts, without the enable.
 * 4바이트 단위 n개를 옮기는 명령이다. DONE과 오류 인터럽트를 사용하며 채널은 아직 활성화하지 않는다. */
static void program(uint32_t n, uint32_t src, uint32_t dst, uint32_t units, uint32_t ctrl)
{
    kw_reg_write32(CH(n, 0x0C), 0x00200202u | ctrl);
    kw_reg_write32(CH(n, 0x10), src);
    kw_reg_write32(CH(n, 0x18), dst);
    kw_reg_write32(CH(n, 0x20), units * 0x00010001u);
    kw_reg_write32(CH(n, 0x30), (dst == DEV ? 0u : 0x10000u) | (src == DEV ? 0u : 1u));
    kw_reg_write32(CH(n, 0x28), src == DEV ? 0x400u : 0x000F0444u);
    kw_reg_write32(CH(n, 0x2C), dst == DEV ? 0x400u : 0x000F0444u);
    kw_reg_write32(CH(n, 0x08), 3u);
}
static void enable(uint32_t n) { kw_reg_write32(CH(n, 0), 1u); }
static void ticks(uint32_t n)
{
    while (n-- != 0u)
        kw_sim_time_advance(1u);
}

static void test_registers(void)
{
    uint32_t i;

    world(4u, 1u, 0u);
    CHECK(kw_reg_read32(UNIT(0xFC8)) == 0x2500043Bu && kw_reg_read32(UNIT(0xFB0)) == 0x00027C30u);
    CHECK(kw_reg_read32(UNIT(0xFB4)) == 0x808u && kw_reg_read32(UNIT(0xFB8)) == 0x600u);
    CHECK(kw_reg_read32(CH(3, 0x0C)) == 0x00200200u && kw_reg_read32(CH(3, 0x28)) == 0x000F0400u && kw_reg_read32(CH(3, 0x2C)) == 0x000F0400u);
    CHECK(kw_reg_read32(CH(0, 0xF8)) == 0x3C9F0001u && kw_reg_read32(CH(0, 0xFC)) == 0x370u && kw_reg_read32(CH(0, 0xC8)) == 0x3A00043Bu);
    CHECK(!violated());
    /* reserved bits, registers that are not there, other widths
     * 예약 비트, 없는 레지스터, 다른 접근 폭 */
    static const struct { uint32_t reg, value; } bad[] = {
        { 0x0C, 0x00200208u }, { 0x0C, 0x08200200u }, { 0x28, 0x01000000u }, { 0x4C, 1u }, { 0x74, 0x20000u }, { 0x74, 1u },
        { 0x78, 2u }, { 0x78, 1u }, { 0x08, 0x10u }, { 0x04, 1u }, { 0x14, 0u }, { 0x90, 0u }, { 0x20, 0x00010002u }, { 0x00, 2u },
        { 0x00, 4u }, { 0x00, 0x10u }, { 0x00, 0x10000u },
    };
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        kw_reg_write32(CH(0, bad[i].reg), bad[i].value);
        CHECK(violated());
    }
    static const struct { uint32_t reg, value; } unit[] = {
        { 0x208, 1u << 18 }, { 0x208, 1u << 19 }, { 0x208, 1u }, { 0x20C, 0xC0000000u }, { 0x20C, 0x100u }, { 0x210, CONTEXT },
        { 0x214, 0x40u }, { 0x2F0, 0x10u }, { 0xFC8, 0u }, { 0x100, 0u },
    };
    for (i = 0; i < sizeof unit / sizeof unit[0]; i++) {
        kw_reg_write32(UNIT(unit[i].reg), unit[i].value);
        CHECK(violated());
    }
    (void)kw_reg_read32(CH(4, 0));
    CHECK(violated());
    (void)kw_reg_read32(CH(0, 0x24));
    CHECK(violated());
    (void)kw_reg_read32(UNIT(0x2FC));
    CHECK(violated());
    (void)kw_reg_read16(UNIT(0x208));
    CHECK(violated());
    kw_reg_write8(CH(0, 0x10), 0u);
    CHECK(violated());
    /* the privileged attribute needs a privileged channel, and a change of that clears the channel
     * 특권 속성에는 특권 채널이 필요하며 이를 바꾸면 채널이 초기화된다. */
    kw_reg_write32(CH(1, 0x28), 0x00000800u);
    CHECK(kw_reg_read32(CH(1, 0x28)) == 0x400u);
    kw_reg_write32(UNIT(0x214), 1u);
    kw_reg_write32(UNIT(0x218), 1u << 17);
    CHECK(kw_reg_read32(CH(1, 0x28)) == 0x000F0400u && kw_reg_read32(UNIT(0x218)) == 1u << 17);
    kw_reg_write32(CH(1, 0x28), 0x00000800u);
    CHECK(kw_reg_read32(CH(1, 0x28)) == 0xC00u);
    kw_reg_write32(UNIT(0x218), 1u << 17);              /* no change / 변경 없음 */
    CHECK(kw_reg_read32(CH(1, 0x28)) == 0xC00u && !violated());
    kw_reg_write32(UNIT(0x218), 1u);
    CHECK(violated());
    world(0u, 1u, 0u);
    CHECK(kw_reg_read32(UNIT(0xFB4)) == 0u && !violated());
    kw_reg_write32(CH(0, 0x4C), 0xA00u);
    CHECK(violated());
}

static void test_copy(void)
{
    world(4u, 1u, 0u);
    kw_reg_write32(UNIT(0x20C), 0x80000001u);
    program(2u, from_bus, to_bus, 16u, 0u);
    CHECK(!violated());
    dma250_model_budget(&dma, 0u);
    enable(2u);
    CHECK(kw_reg_read32(CH(2, 0)) == 1u && kw_reg_read32(UNIT(0x2F4)) == 4u);
    kw_reg_write32(CH(2, 0x10), 0u);                    /* locked / 잠금 대상(locked) */
    CHECK(violated());
    kw_reg_write32(CH(2, 0x08), 0u);
    CHECK(violated());
    enable(2u);
    CHECK(violated());
    kw_reg_write32(UNIT(0x214), 2u);
    kw_reg_write32(UNIT(0x218), 0u);
    CHECK(violated());
    ticks(1u);
    CHECK(kw_reg_read32(CH(2, 0x20)) == 0x0010000Eu);   /* two units wait in the FIFO / 두 단위가 FIFO에서 대기한다. */
    dma250_model_budget(&dma, 5u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(2, 0x20)) == 0x000B0009u && kw_reg_read32(CH(2, 0x18)) == to_bus + 20u);
    CHECK(kw_sim_irq_level(COMBINED) == 0 && kw_reg_read32(UNIT(0x200)) == 0u);
    dma250_model_budget(&dma, ~0u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(2, 0)) == 0u && kw_reg_read32(CH(2, 4)) == 0x00010001u && kw_reg_read32(CH(2, 0x20)) == 0u);
    CHECK(kw_sim_irq_level(COMBINED) == 1 && kw_sim_irq_level(LINES + 2u) == 1 && kw_sim_irq_level(LINES) == 0);
    CHECK(kw_reg_read32(UNIT(0x200)) == 4u && (kw_reg_read32(UNIT(0x208)) & 1u) != 0u);
    kw_reg_write32(CH(2, 8), 0u);                       /* a pending interrupt stays / 대기 중인 인터럽트는 그대로 남는다. */
    CHECK(kw_sim_irq_level(LINES + 2u) == 1);
    kw_reg_write32(UNIT(0x20C), 0u);
    CHECK(kw_sim_irq_level(COMBINED) == 0 && kw_sim_irq_level(LINES + 2u) == 1);
    kw_reg_write32(CH(2, 4), 1u << 16);
    CHECK(kw_sim_irq_level(LINES + 2u) == 0 && !violated());
    look();
    CHECK(memcmp(from, to, 64u) == 0 && to[64] == 0xEEu);

    /* a stop: what is in the FIFO is lost, and the halves differ
     * 정지하면 FIFO에 든 내용은 사라지고 상하위 절반의 값이 달라진다. */
    program(0u, from_bus, to_bus + 512u, 16u, 0u);
    dma250_model_budget(&dma, 5u);
    enable(0u);
    ticks(1u);
    dma250_model_stop_delay(&dma, 3u);
    kw_reg_write32(CH(0, 0), 8u);
    dma250_model_budget(&dma, ~0u);
    ticks(2u);
    CHECK(kw_reg_read32(CH(0, 0)) == 9u && kw_reg_read32(CH(0, 0x20)) == 0x000B0009u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(0, 0)) == 0u && kw_reg_read32(CH(0, 4)) == 1u << 19 && kw_sim_irq_level(LINES) == 0);
    CHECK(kw_reg_read32(CH(0, 0x20)) == 0x000B0009u && !violated());
    kw_reg_write32(CH(0, 0), 8u);                       /* ignored by an idle channel / 유휴 채널은 무시한다. */
    ticks(5u);
    CHECK(kw_reg_read32(CH(0, 0)) == 0u);
    kw_reg_write32(CH(0, 0x28), 0x400u);                /* enabled again like this it is a configuration error
                                                         * 이대로 다시 활성화하면 설정 오류다. */
    enable(0u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(0, 4)) == 0x00020002u && kw_reg_read32(CH(0, 0x90)) == 0x02000002u);
    kw_reg_write32(CH(0, 4), 1u << 17);
    CHECK(kw_reg_read32(CH(0, 0x90)) == 0u && !violated());

    /* an address that stays, with the attributes of memory
     * 메모리 속성을 쓰면서 증가하지 않는 주소 */
    program(0u, from_bus, to_bus, 4u, 0u);
    kw_reg_write32(CH(0, 0x30), 1u);
    enable(0u);
    CHECK(violated());
    ticks(2u);
    /* wider than the bus; reserved encodings
     * 버스보다 넓은 폭과 예약된 인코딩 */
    static const uint32_t ctrl[] = { 0x00200203u, 0x00200402u, 0x00400202u, 0x00280202u };
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        program(0u, from_bus, to_bus, 4u, 0u);
        kw_reg_write32(CH(0, 0x0C), ctrl[i]);
        enable(0u);
        ticks(1u);
        CHECK(kw_reg_read32(CH(0, 0x90)) == 0x02000002u && kw_reg_read32(CH(0, 0)) == 0u);
    }
    /* a bus error comes with STAT_STOPPED
     * 버스 오류와 함께 STAT_STOPPED가 설정된다. */
    program(0u, from_bus, 0xF0000000u, 4u, 0u);
    enable(0u);
    ticks(1u);
    CHECK(violated() && kw_reg_read32(CH(0, 4)) == 0x000A0002u && kw_reg_read32(CH(0, 0x90)) == 1u);
}

static uint32_t receive(uint32_t units, uint32_t blksize)
{
    kw_reg_write32(CH(1, 0x4C), 0xA00u | (blksize - 1u) << 16);
    program(1u, DEV, to_bus, units, 1u << 25);
    enable(1u);
    ticks(2u);
    return units - (kw_reg_read32(CH(1, 0x20)) >> 16);
}

static void stop(uint32_t n)
{
    kw_reg_write32(CH(n, 0), 8u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(n, 0)) == 0u);
}

/* How the controller answers the requests: a single one while a whole block is left gets nothing.
 * 컨트롤러가 요청에 응답하는 방식이다. 한 블록이 온전히 남아 있으면 단일 요청은 처리하지 않는다. */
static void test_requests(void)
{
    world(2u, 1u, 0u);                          /* channel 2 has no trigger inputs / 채널 2에는 트리거 입력이 없다. */
    dmadev_requests(&dev, 1, 0);
    CHECK(receive(16u, 1u) == 0u && (kw_reg_read32(CH(1, 4)) & 1u << 24) != 0u);
    CHECK(dmadev_feed(&dev, from, 3u) == 3u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(1, 0x20)) == 0x000D000Du);
    stop(1u);
    CHECK(dmadev_feed(&dev, from, 7u) == 7u && receive(16u, 4u) == 4u);
    CHECK(dmadev_feed(&dev, from, 1u) == 1u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(1, 0x20)) == 0x00080008u);
    stop(1u);
    CHECK(dmadev_feed(&dev, from, 6u) == 6u && receive(5u, 4u) == 5u);  /* a block, and the tail by a single request
         * 블록 하나를 처리하고 나머지는 단일 요청으로 처리한다. */
    CHECK(kw_reg_read32(CH(1, 0)) == 0u);
    dma250_model_single_only(&dma, 1);
    CHECK(dmadev_feed(&dev, from, 8u) == 8u && receive(5u, 4u) == 0u);
    stop(1u);
    CHECK(receive(3u, 4u) == 3u && receive(6u, 1u) == 6u);
    dma250_model_single_only(&dma, 0);
    CHECK(!violated() && dmadev_count(&dev, DMADEV_UNPACED) == 0u);

    dmadev_requests(&dev, 0, 1);
    kw_reg_write32(CH(1, 0x50), 0xA00u | 3u << 16);
    program(1u, from_bus, DEV, 20u, 1u << 26);
    enable(1u);
    ticks(3u);
    CHECK(kw_reg_read32(CH(1, 0x20)) >> 16 == 4u && (kw_reg_read32(CH(1, 4)) & 1u << 25) != 0u);     /* 16 deep
         * 깊이는 16이다. */
    CHECK(dmadev_drain(&dev, to, 4u) == 4u);
    ticks(2u);
    CHECK(kw_reg_read32(CH(1, 0)) == 0u && !violated());

    enable(1u);                                 /* a size of 0 with flow control / 흐름 제어를 사용하면서 크기가 0인 경우 */
    CHECK(dmadev_drain(&dev, to, 16u) == 16u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(1, 0x90)) == 0x04000002u && !violated());
    program(1u, from_bus, DEV, 4u, 3u << 25);
    enable(1u);
    CHECK(violated());
    stop(1u);
    kw_reg_write32(CH(1, 0x50), 0x200u);        /* a command trigger / 명령 트리거 */
    program(1u, from_bus, DEV, 4u, 1u << 26);
    enable(1u);
    CHECK(violated());
    stop(1u);
    kw_reg_write32(CH(2, 0x4C), 0xA00u);
    program(2u, DEV, to_bus, 4u, 1u << 25);
    CHECK(!violated());
    enable(2u);
    CHECK(violated());
}

static void test_rings(void)
{
    world(4u, 1u, 0u);
    dmadev_requests(&dev, 1, 0);
    kw_reg_write32(CH(1, 0x4C), 0xA00u);
    program(1u, DEV, to_bus, 4u, 7u << 18 | 3u << 21 | 1u << 25);
    kw_reg_write32(CH(1, 0x74), 1u << 16);
    enable(1u);
    CHECK(dmadev_feed(&dev, from, 6u) == 6u);
    ticks(2u);
    CHECK(kw_reg_read32(CH(1, 0x20)) == 0x00020002u && kw_reg_read32(CH(1, 0x18)) == to_bus + 8u);
    CHECK((kw_reg_read32(CH(1, 4)) & 0x00010001u) == 0x00010001u && kw_reg_read32(CH(1, 0)) == 1u);
    stop(1u);
    /* DONE only at the end of a command that never ends
     * 끝나지 않는 명령의 끝에서만 DONE이 발생한다. */
    program(1u, DEV, to_bus, 2u, 7u << 18 | 1u << 25);
    kw_reg_write32(CH(1, 4), 0xF0000u);
    enable(1u);
    CHECK(dmadev_feed(&dev, from, 5u) == 5u);
    ticks(3u);
    CHECK((kw_reg_read32(CH(1, 4)) & 1u << 16) == 0u && kw_reg_read32(CH(1, 0x20)) == 0x00010001u && !violated());
    stop(1u);
}

static void test_context(void)
{
    uint32_t i;

    world(4u, 0u, 1u);                          /* channel 0 runs at reset / 리셋할 때 채널 0이 실행된다. */
    CHECK(kw_reg_read32(UNIT(0x2F4)) == 1u && kw_reg_read32(CH(0, 0)) == 1u && !violated());
    (void)kw_reg_read32(CH(1, 4));
    CHECK(violated());
    kw_reg_write32(UNIT(0x214), 1u);
    kw_reg_write32(UNIT(0x218), 0u);
    CHECK(violated());
    kw_reg_write32(UNIT(0x210), CONTEXT);
    CHECK(violated());                          /* an active channel / 활성 채널 */
    stop(0u);
    kw_reg_write32(UNIT(0x210), CONTEXT);
    ticks(1u);
    CHECK(kw_reg_read32(CH(1, 4)) == 0u && context.byte[0] == 0u && context.byte[4u * 64u - 1u] == 0u && context.byte[4u * 64u] == 0x5Au);
    CHECK(!violated());

    /* an error on channel 1: it raises STAT_ERR, the others and those enabled later only STAT_STOPPED
     * 채널 1에서 오류가 나면 해당 채널은 STAT_ERR를 설정하고 다른 채널과 나중에 활성화된 채널은 STAT_STOPPED만 설정한다. */
    dma250_model_budget(&dma, 0u);
    for (i = 0; i < 3u; i++) {
        program(i, from_bus, to_bus + 128u * i, 8u, 0u);
        enable(i);
    }
    dma250_model_ctxerr(&dma, 1u);
    ticks(2u);
    CHECK(kw_reg_read32(CH(1, 4)) == 0x00020002u && kw_reg_read32(CH(1, 0x90)) == 0x100u);
    CHECK(kw_reg_read32(CH(0, 4)) == 1u << 19 && kw_reg_read32(CH(2, 4)) == 1u << 19 && kw_reg_read32(UNIT(0x200)) == 2u);
    CHECK(kw_reg_read32(UNIT(0x2F4)) == 0u && (kw_reg_read32(UNIT(0x208)) & 1u << 20) != 0u);
    program(3u, from_bus, to_bus, 8u, 0u);
    enable(3u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(3, 4)) == 1u << 19);
    kw_reg_write32(UNIT(0x208), 1u << 20);
    dma250_model_budget(&dma, ~0u);
    program(3u, from_bus, to_bus, 8u, 0u);
    enable(3u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(3, 4)) == 0x00010001u && !violated());

    kw_reg_write32(UNIT(0x210), 0x60000u);      /* nothing answers there / 이 주소에는 응답이 없다. */
    ticks(1u);
    CHECK(violated());
    program(2u, from_bus, to_bus, 8u, 0u);
    enable(2u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(2, 0x90)) == 0x100u);
}

static void test_pace(void)
{
    world(4u, 1u, 0u);
    dma250_model_eager(&dma, 1);
    program(0u, from_bus, to_bus, 16u, 0u);
    enable(0u);
    CHECK(kw_reg_read32(CH(0, 0)) == 0u && kw_reg_read32(CH(0, 4)) == 0x00010001u && kw_sim_irq_level(LINES) == 1);
    dma250_model_eager(&dma, 0);
    dma250_model_done_early(&dma, 1);
    program(0u, from_bus, to_bus, 16u, 0u);
    enable(0u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(0, 0)) == 1u && kw_reg_read32(CH(0, 4)) == 0x00010001u);
    ticks(1u);
    CHECK(kw_reg_read32(CH(0, 0)) == 0u && kw_reg_read32(CH(0, 4)) == 0x00010001u);
    dma250_model_done_early(&dma, 0);
    /* the higher priority goes first
     * 우선순위가 높은 쪽이 먼저 진행한다. */
    program(0u, from_bus, to_bus, 16u, 2u << 4);
    program(3u, from_bus, to_bus + 128u, 16u, 3u << 4);
    dma250_model_budget(&dma, 16u);
    enable(0u);
    enable(3u);
    ticks(2u);
    CHECK(kw_reg_read32(CH(3, 0x20)) == 0u && kw_reg_read32(CH(0, 0x20)) >> 16 == 16u && !violated());
}

int main(void)
{
    test_registers();
    test_copy();
    test_requests();
    test_rings();
    test_context();
    test_pace();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
