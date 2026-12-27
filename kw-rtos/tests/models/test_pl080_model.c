/* Self test of the model of the PL080 and the PL081: a driver test trusts it to see a mistake of the driver, so every mistake is
 * made here, with bare register accesses.
 * PL080과 PL081 모델의 자체 테스트다. 드라이버 테스트는 모델이 드라이버의 실수를 감지할 것으로 기대하므로 레지스터에 직접
 * 접근해 모든 실수를 재현한다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include <kw/reg.h>
#include "kw_sim_bus.h"
#include "pl080_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DMA  0x4000u
#define DEV  0x6000u                /* the register of a peripheral / 주변 장치의 레지스터 */
#define REQ  10u                    /* first request line / 첫 요청 라인 */
#define COPY 0x9C480000u            /* Control of a copy of words: I, privileged, both addresses advance
                                     * 워드 복사용 Control 값이다. I 비트와 특권 속성을 설정하고 양쪽 주소를 모두 증가시킨다. */
#define ON   0xC001u                /* Configuration: ITC, IE, E / Configuration에 ITC, IE, E를 설정한다. */

static struct pl080_model hw;
static uint32_t dev_reads, dev_writes, dev_sum;

static uint32_t dev_read(void *m, uint32_t off, uint32_t width) { (void)m; (void)off; (void)width; return ++dev_reads; }
static void dev_write(void *m, uint32_t off, uint32_t width, uint32_t v) { (void)m; (void)off; (void)width; dev_writes++; dev_sum += v; }

static uint8_t from[256] __attribute__((aligned(4))), to[256] __attribute__((aligned(4)));
static uint32_t src, dst;

static uint32_t get(uint32_t off) { return kw_reg_read32(DMA + off); }
static void     put(uint32_t off, uint32_t v) { kw_reg_write32(DMA + off, v); }

static void world(uint32_t part, uint32_t id3)
{
    static const struct kw_sim_model_ops dev = { dev_read, dev_write, NULL };
    static const struct kw_sim_region regions[2] = {
        { DMA, PL080_MODEL_SIZE, &pl080_model_ops, &hw, "dma" }, { DEV, 4u, &dev, NULL, "dev" } };
    const struct kw_sim_model_cfg cfg = { .irq = { 5u, 6u, 7u }, .param = { part, REQ, 0u, id3 } };
    uint32_t i;

    kw_sim_bus_reset();
    pl080_model_init(&hw, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&regions[0]) == KW_OK && kw_sim_bus_map(&regions[1]) == KW_OK);
    dev_reads = dev_writes = dev_sum = 0u;
    for (i = 0u; i < sizeof from; i++)
        from[i] = (uint8_t)(i + 1u);
    memset(to, 0, sizeof to);
    CHECK(kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &src) == KW_OK && kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
    put(0x030u, 1u);
}

static void end(void)
{
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, src);
    kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, dst);
}

static void start(uint32_t n, uint32_t s, uint32_t d, uint32_t lli, uint32_t control, uint32_t config)
{
    put(0x100u + 0x20u * n, s);
    put(0x104u + 0x20u * n, d);
    put(0x108u + 0x20u * n, lli);
    put(0x10Cu + 0x20u * n, control);
    put(0x110u + 0x20u * n, config);
}

/* 1: at least one violation since the last look.
 * 마지막 확인 이후 위반이 하나라도 있으면 1이다. */
static int violated(void)
{
    uint32_t n = kw_sim_violations;

    kw_sim_violations = 0u;
    return n != 0u;
}

static void test_registers(void)
{
    static const uint32_t untouchable[] = { 0x020u, 0x024u, 0x028u, 0x02Cu, 0x038u, 0x114u, 0x200u, 0x500u, 0x504u, 0xFDCu };
    static const uint32_t read_only[] = { 0x000u, 0x004u, 0x00Cu, 0x014u, 0x018u, 0x01Cu, 0xFE0u, 0xFF0u };
    uint32_t i;

    world(0x80u, 0u);
    CHECK(get(0xFE0u) == 0x80u && get(0xFE4u) == 0x10u && get(0xFE8u) == 0x14u && get(0xFECu) == 0x0Au);
    CHECK(get(0xFF0u) == 0x0Du && get(0xFF4u) == 0xF0u && get(0xFF8u) == 0x05u && get(0xFFCu) == 0xB1u);
    CHECK(get(0x030u) == 1u && !violated());
    for (i = 0u; i < sizeof untouchable / sizeof untouchable[0]; i++) {
        (void)get(untouchable[i]);
        CHECK(violated());
        put(untouchable[i], 0u);
        CHECK(violated());
    }
    for (i = 0u; i < sizeof read_only / sizeof read_only[0]; i++) {
        put(read_only[i], 0u);
        CHECK(violated());
    }
    CHECK(get(0x008u) == 0u && violated() && get(0x010u) == 0u && violated());      /* write only / 쓰기 전용 */
    (void)kw_reg_read8(DMA + 0x01Cu);
    CHECK(violated());
    kw_reg_write16(DMA + 0x030u, 1u);
    CHECK(violated());
    put(0x030u, 3u);
    CHECK(violated());                                                              /* a big-endian bus master
         * 빅 엔디언 버스 마스터 */
    put(0x034u, 0x10000u);
    CHECK(violated());
    put(0x034u, 0xA5u);
    CHECK(get(0x034u) == 0xA5u && !violated());
    end();
    world(0x81u, 0u);
    CHECK(get(0xFE0u) == 0x81u && get(0xFECu) == 0x00u && get(0x120u) == 0u && !violated());
    (void)get(0x140u);
    CHECK(violated());                                                              /* there is no channel 2 / 채널 2가 없다. */
    put(0x008u, 4u);
    CHECK(violated());
    end();
}

static void test_copy(void)
{
    world(0x80u, 0u);
    pl080_model_set(&hw, PL080_KNOB_STEP, 3u);
    start(7u, src, dst, 0u, COPY | 16u, ON);
    CHECK(get(0x01Cu) == 0x80u && get(0x000u) == 0u && (get(0x1ECu) & 0xFFFu) == 16u);
    kw_sim_time_advance(1u);
    CHECK((get(0x1ECu) & 0xFFFu) == 13u && get(0x1E4u) == dst + 12u);
    CHECK((get(0x1F0u) & (1u << 17)) != 0u);                /* it has read ahead / 미리 읽었다. */
    kw_sim_time_advance(1u);
    pl080_model_set(&hw, PL080_KNOB_STEP, 64u);
    kw_sim_time_advance(1u);
    CHECK(get(0x01Cu) == 0u && get(0x000u) == 0x80u && get(0x004u) == 0x80u && get(0x014u) == 0x80u && get(0x00Cu) == 0u);
    CHECK((get(0x1ECu) & 0xFFFu) == 0u && (get(0x1F0u) & 1u) == 0u);
    CHECK(kw_sim_irq_level(5u) == 1 && kw_sim_irq_level(6u) == 1 && kw_sim_irq_level(7u) == 0);
    put(0x1F0u, 0u);                                        /* the mask hides the request, it does not clear it
                                                             * 마스크는 요청을 가릴 뿐 지우지 않는다. */
    CHECK(get(0x000u) == 0u && get(0x014u) == 0x80u && kw_sim_irq_level(5u) == 0);
    put(0x008u, 0x7Fu);
    CHECK(get(0x014u) == 0x80u);
    put(0x008u, 0x80u);
    CHECK(get(0x014u) == 0u);
    /* without the bit I there is no request
     * I 비트가 없으면 요청이 없다. */
    start(0u, src, dst, 0u, (COPY & ~(1u << 31)) | 4u, ON);
    kw_sim_time_advance(1u);
    CHECK(get(0x01Cu) == 0u && get(0x014u) == 0u);
    /* a block of no units never ends
     * 단위가 하나도 없는 블록은 끝나지 않는다. */
    start(0u, src, dst, 0u, COPY, ON);
    kw_sim_time_advance(1000u);
    CHECK(get(0x01Cu) == 1u && get(0x014u) == 0u);
    put(0x110u, 0u);
    CHECK(get(0x01Cu) == 0u && !violated());
    end();
    CHECK(memcmp(from, to, 64u) == 0 && to[64] == 0u);
}

static void test_mistakes(void)
{
    static const struct { uint32_t s, d, lli, control, config; } bad[] = {
        { 1u, 0u, 0u, COPY | 4u, ON },                              /* an address that is not aligned / 정렬되지 않은 주소 */
        { 0u, 2u, 0u, COPY | 4u, ON },
        { 0u, 0u, 2u, COPY | 4u, ON },                              /* a reserved bit of LLI / LLI의 예약 비트 */
        { 0u, 0u, 0u, 0x9C6C0004u, ON },                            /* units of 64 bits / 64비트 단위 */
        { 0u, 0u, 0u, 0x9C440004u, ON },                            /* two widths / 서로 다른 두 폭 */
        { 0u, 0u, 0u, COPY | 1u << 12 | 4u, ON },                   /* two bursts / 서로 다른 두 버스트 크기 */
        { 0u, 0u, 0u, COPY | 4u, ON | 1u << 18 },                   /* Halt / Halt 정지 기능 */
        { 0u, 0u, 0u, COPY | 4u, ON | 1u << 16 },                   /* Lock / Lock 잠금 기능 */
        { 0u, 0u, 0u, COPY | 4u, ON | 1u << 10 },                   /* a reserved bit / 예약된 비트 */
        { 0u, 0u, 0u, COPY | 4u, ON | 3u << 11 },                   /* from peripheral to peripheral / 주변 장치 간 전송 */
        { 0u, 0u, 0u, COPY | 4u, ON | 1u << 11 },                   /* the address of a peripheral that advances
             * 증가하는 주변 장치 주소 */
    };
    uint32_t i;

    world(0x80u, 0u);
    pl080_model_set(&hw, PL080_KNOB_BUDGET, 0u);
    for (i = 0u; i < sizeof bad / sizeof bad[0]; i++) {
        start(0u, src + bad[i].s, dst + bad[i].d, bad[i].lli, bad[i].control, bad[i].config);
        CHECK(violated());
        put(0x110u, 0u);
        CHECK(!violated());
    }
    start(0u, src, dst, 0u, COPY | 4u, ON);
    CHECK(!violated());
    put(0x104u, dst);
    CHECK(violated());                                              /* the channel is on / 채널이 켜져 있다. */
    put(0x110u, ON | 1u << 18);
    CHECK(violated() && pl080_model_get(&hw, PL080_COUNT_E_WRITES) == 1u);
    put(0x030u, 0u);
    CHECK(violated());
    put(0x030u, 1u);
    put(0x110u, 0u);
    put(0x110u, ON);                                                /* not programmed again since it was stopped
         * 정지한 뒤 다시 설정하지 않았다. */
    CHECK(violated());
    put(0x110u, 0u);
    put(0x030u, 0u);
    CHECK(!violated());
    start(0u, src, dst, 0u, COPY | 4u, ON);
    CHECK(violated());                                              /* the controller is off / 컨트롤러가 꺼졌다. */
    put(0x110u, 0u);
    end();
    world(0x81u, 0u);
    start(0u, src, dst, 0u, COPY | 1u << 24 | 4u, ON);
    CHECK(violated());                                              /* one bus master / 버스 마스터 하나 */
    end();
}

static void test_requests(void)
{
    const uint32_t line = 3u, burst = REQ + 2u * line, one = burst + 1u;

    world(0x80u, 0u);
    /* to memory, bursts of 4, 6 units: single requests count only for the last two
     * 메모리로 6단위를 버스트 크기 4로 옮긴다. 마지막 두 단위에서만 단일 요청이 유효하다. */
    start(1u, DEV, dst, 0u, 0x98489006u, ON | 2u << 11 | line << 1);
    kw_sim_req_set(NULL, one, 1);
    kw_sim_time_advance(5u);
    CHECK(dev_reads == 0u);
    kw_sim_req_set(NULL, burst, 1);
    kw_sim_req_set(NULL, one, 0);
    kw_sim_time_advance(5u);
    CHECK(dev_reads == 4u && (get(0x12Cu) & 0xFFFu) == 2u && get(0x01Cu) == 2u);
    kw_sim_req_set(NULL, one, 1);
    kw_sim_time_advance(5u);
    CHECK(dev_reads == 6u && get(0x004u) == 2u && pl080_model_get(&hw, PL080_COUNT_TC_PULSES) == 1u);
    put(0x008u, 2u);
    /* to the peripheral, bursts of 4, 6 units: burst requests only, also for the rest; memory is read ahead
     * 주변 장치로 6단위를 버스트 크기 4로 옮긴다. 나머지까지 버스트 요청만 사용하고 메모리를 미리 읽는다. */
    kw_sim_req_set(NULL, burst, 0);
    start(1u, src, DEV, 0u, 0x94480006u | 9u << 12, ON | 1u << 11 | line << 6);
    kw_sim_time_advance(5u);
    CHECK(dev_writes == 0u && get(0x120u) == src + 16u && (get(0x130u) & (1u << 17)) != 0u);
    kw_sim_req_set(NULL, burst, 1);
    kw_sim_time_advance(5u);
    CHECK(dev_writes == 6u && get(0x004u) == 2u && !violated());
    /* erratum 313733
     * 정오표 313733 */
    put(0x008u, 2u);
    kw_sim_req_set(NULL, burst, 0);
    pl080_model_set(&hw, PL080_KNOB_SREQ_EARLY, 1u);
    start(1u, DEV, dst, 0u, 0x98489006u, ON | 2u << 11 | line << 1);
    kw_sim_time_advance(5u);
    CHECK(dev_reads == 12u && get(0x01Cu) == 0u && !violated());
    end();
}

static void test_items(void)
{
    static uint32_t item[8] __attribute__((aligned(4)));
    uint32_t bus;

    world(0x80u, 0u);
    item[0] = src + 64u; item[1] = dst + 64u; item[2] = 0u; item[3] = COPY | 8u;
    CHECK(kw_dma_map(item, sizeof item, KW_DMA_TO_DEVICE, &bus) == KW_OK);
    item[2] = item[3] = 0xFFFFFFFFu;                                /* written behind the back of the controller: it does not see it
         * 컨트롤러가 모르게 써서 변경을 감지하지 못한다. */
    pl080_model_set(&hw, PL080_KNOB_TC_LEAD, 3u);
    start(0u, src, dst, bus, (COPY & ~(1u << 31)) | 16u, ON);
    kw_sim_time_advance(1u);
    CHECK(get(0x01Cu) == 1u && get(0x108u) == bus && (get(0x10Cu) & 0xFFFu) == 0u);         /* between two blocks
         * 두 블록 사이 */
    kw_sim_time_advance(1u);
    CHECK(get(0x004u) == 1u && get(0x01Cu) == 1u && get(0x108u) == 0u && get(0x01Cu) == 0u);        /* off after three accesses
         * 세 번 접근한 뒤 꺼진다. */
    CHECK(pl080_model_get(&hw, PL080_COUNT_ITEMS) == 1u && !violated());
    put(0x008u, 1u);
    pl080_model_set(&hw, PL080_KNOB_TC_EVERY_BLOCK, 1u);
    start(0u, src, dst, bus, (COPY & ~(1u << 31)) | 16u, ON);
    kw_sim_time_advance(1u);
    CHECK(get(0x004u) == 1u && get(0x01Cu) == 1u);
    kw_dma_unmap(item, sizeof item, KW_DMA_TO_DEVICE, bus);
    kw_sim_time_advance(1u);
    CHECK(violated() && get(0x00Cu) == 1u && get(0x01Cu) == 0u);    /* an item that is not there: a bus error
         * 없는 항목에 접근해 버스 오류가 난다. */
    CHECK(kw_sim_irq_level(7u) == 1);
    put(0x010u, 1u);
    CHECK(get(0x018u) == 0u);
    end();
    CHECK(memcmp(from, to, 96u) == 0 && to[96] == 0u);
}

static void test_abort(void)
{
    world(0x80u, 0u);
    pl080_model_set(&hw, PL080_KNOB_STEP, 1u);
    pl080_model_set(&hw, PL080_KNOB_DISABLE_DELAY, 2u);
    start(0u, src, dst, 0u, COPY | 16u, ON);
    kw_sim_time_advance(1u);
    put(0x110u, 0u);
    CHECK(get(0x01Cu) == 1u && (get(0x10Cu) & 0xFFFu) == 15u);
    kw_sim_time_advance(1u);
    CHECK(get(0x01Cu) == 1u && (get(0x10Cu) & 0xFFFu) == 14u);      /* the access that was on the bus
         * 이미 버스에서 진행 중이던 접근 */
    kw_sim_time_advance(1u);
    CHECK(get(0x01Cu) == 0u && (get(0x10Cu) & 0xFFFu) == 14u && get(0x014u) == 0u);
    /* a controller that does not listen goes on
     * 요청을 듣지 않는 컨트롤러는 계속 동작한다. */
    pl080_model_set(&hw, PL080_KNOB_DISABLE_DELAY, ~0u);
    start(0u, src, dst, 0u, COPY | 16u, ON);
    put(0x110u, 0u);
    kw_sim_time_advance(1u);
    kw_sim_time_advance(1u);
    CHECK(get(0x01Cu) == 1u && (get(0x10Cu) & 0xFFFu) == 14u);
    pl080_model_set(&hw, PL080_KNOB_DISABLE_DELAY, 0u);
    CHECK(get(0x01Cu) == 0u && !violated());
    end();
}

/* Erratum 756021: the OLD content of the register, once, in a global register only.
 * 정오표 756021에 따라 레지스터의 이전 값이 전역 레지스터에서만 한 번 보인다. */
static void test_erratum(void)
{
    world(0x80u, 0u);
    pl080_model_set(&hw, PL080_KNOB_ERRATUM_756021, 1u);
    pl080_model_set(&hw, PL080_KNOB_BUDGET, 0u);
    start(0u, src, dst, 0u, COPY | 16u, ON);
    CHECK(get(0x01Cu) == 1u);                                       /* the register held 0 / 레지스터에 0이 들어 있었다. */
    put(0x110u, 0u);
    CHECK(get(0x01Cu) == (ON | 0u) && get(0x01Cu) == 0u && pl080_model_get(&hw, PL080_COUNT_CORRUPTED) == 1u);
    put(0x100u, 0u);
    CHECK(get(0x104u) == dst && get(0x01Cu) == 0u);                 /* a read of a channel register in between
         * 중간에 채널 레지스터를 읽는다. */
    put(0x100u, src);
    put(0x034u, 0u);
    CHECK(get(0x01Cu) == 0u && pl080_model_get(&hw, PL080_COUNT_CORRUPTED) == 1u && !violated());
    end();
}

int main(void)
{
    test_registers();
    test_copy();
    test_mistakes();
    test_requests();
    test_items();
    test_abort();
    test_erratum();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
