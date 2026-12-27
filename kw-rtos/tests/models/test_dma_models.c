/* Self test of the models behind the DMA tests: the peripheral dmadev, the plain memory and the synthetic controller. A test
 * trusts them to see a mistake of a driver: here every mistake is made.
 * DMA 테스트가 사용하는 주변 장치 dmadev, 일반 메모리, 모의 컨트롤러 모델의 자체 테스트다. 테스트는 모델이 드라이버의 실수를
 * 찾아낼 것으로 기대하므로 여기서 모든 실수를 재현한다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include <kw/reg.h>
#include "dmadev_model.h"
#include "kw_sim_bus.h"
#include "ram_model.h"
#include "simdma_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DEV 0x1000u
#define RAM 0x2000u
#define DMA 0x4000u
static struct dmadev_model dev;
static struct ram_model ram;
static struct simdma_model dma;

static void world(void)
{
    static const struct kw_sim_region regions[3] = {
        { DEV, DMADEV_SIZE, &dmadev_model_ops, &dev, "dev" },
        { RAM, RAM_MODEL_SIZE + 0x100u, &ram_model_ops, &ram, "ram" },      /* larger than the model: for one check
             * 한 검사를 위해 모델보다 크게 잡는다. */
        { DMA, SIMDMA_SIZE, &simdma_model_ops, &dma, "dma" },
    };
    const struct kw_sim_model_cfg dev_cfg = { .irq = { 5u }, .param = { 2u, 8u, 4u, 10u, 12u } };
    const struct kw_sim_model_cfg ram_cfg = { .param = { 0x5Au } };
    const struct kw_sim_model_cfg dma_cfg = { .irq = { 6u }, .param = { 4u, 0x1Fu, 64u, 0u, 10u } };
    uint32_t i;

    kw_sim_bus_reset();
    dmadev_model_init(&dev, &kw_sim_host_env, &dev_cfg);
    ram_model_init(&ram, &kw_sim_host_env, &ram_cfg);
    simdma_model_init(&dma, &kw_sim_host_env, &dma_cfg);
    for (i = 0; i < 3u; i++)
        CHECK(kw_sim_bus_map(&regions[i]) == KW_OK);
}

/* 1: exactly one violation since the last look.
 * 마지막 확인 이후 위반이 정확히 하나면 1이다. */
static int one_violation(void)
{
    uint32_t n = kw_sim_violations;

    kw_sim_violations = 0u;
    return n == 1u;
}

static int level(uint32_t line) { return kw_sim_req_get(NULL, line); }
#define LEVELS(rx_burst, rx_one, tx_burst, tx_one) \
    (level(10u) == (rx_burst) && level(11u) == (rx_one) && level(12u) == (tx_burst) && level(13u) == (tx_one))

static void test_dmadev(void)
{
    static const uint8_t data[20] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20 };
    uint8_t out[20];
    uint32_t i;

    world();
    CHECK(LEVELS(0, 0, 0, 0));                          /* off / 꺼짐 */
    CHECK(dmadev_feed(&dev, data, 3u) == 3u && LEVELS(0, 0, 0, 0));
    dmadev_requests(&dev, 1, 1);
    CHECK(LEVELS(0, 1, 1, 1));
    CHECK(dmadev_feed(&dev, data + 6, 7u) == 5u && LEVELS(1, 1, 1, 1));     /* 8 units deep / 깊이는 8단위다. */
    CHECK(kw_reg_read16(DEV) == 0x0201u && kw_reg_read16(DEV) == 0x0403u);
    for (i = 0; i < 3u; i++)
        (void)kw_reg_read16(DEV);
    CHECK(LEVELS(0, 1, 1, 1) && kw_reg_read16(DEV) == 0x0C0Bu);
    (void)kw_reg_read16(DEV);
    (void)kw_reg_read16(DEV);
    CHECK(LEVELS(0, 0, 1, 1) && dmadev_count(&dev, DMADEV_READS) == 8u && kw_sim_violations == 0u);
    (void)kw_reg_read16(DEV);
    CHECK(one_violation() && dmadev_count(&dev, DMADEV_UNPACED) == 1u && dmadev_count(&dev, DMADEV_READS) == 8u);

    for (i = 0; i < 8u; i++) {
        kw_reg_write16(DEV, (uint16_t)(0x0101u * i));
        CHECK(LEVELS(0, 0, i < 4u, i < 7u));
    }
    CHECK(kw_sim_violations == 0u);
    kw_reg_write16(DEV, 0u);
    CHECK(one_violation() && dmadev_count(&dev, DMADEV_UNPACED) == 2u && dmadev_count(&dev, DMADEV_WRITES) == 8u);
    CHECK(dmadev_drain(&dev, out, 3u) == 3u && out[2] == 1u && out[5] == 2u && LEVELS(0, 0, 0, 1));
    CHECK(dmadev_drain(&dev, out, 10u) == 5u && out[9] == 7u && LEVELS(0, 0, 1, 1));
    dmadev_singles(&dev, 0);
    CHECK(LEVELS(0, 0, 1, 0));
    dmadev_singles(&dev, 1);

    /* registers
     * 레지스터 */
    (void)kw_reg_read32(DEV);
    CHECK(one_violation());
    kw_reg_write8(DEV, 0u);
    CHECK(one_violation());
    (void)kw_reg_read32(DEV + 0xCu);
    CHECK(one_violation());
    CHECK(kw_reg_read32(DEV + DMADEV_CTRL) == (4u << 8 | DMADEV_CTRL_TX_REQ | DMADEV_CTRL_RX_REQ));
    kw_reg_write32(DEV + DMADEV_CTRL, 8u << 8 | DMADEV_CTRL_TX_REQ);
    CHECK(kw_sim_violations == 0u && LEVELS(0, 0, 1, 1));
    kw_reg_write16(DEV, 0u);
    CHECK(LEVELS(0, 0, 0, 1));                          /* 7 free places are less than 8 / 빈자리 7개는 8개보다 적다. */
    kw_reg_write32(DEV + DMADEV_CTRL, 9u << 8);         /* deeper than the FIFO / FIFO 깊이를 넘는다. */
    CHECK(one_violation());
    kw_reg_write32(DEV + DMADEV_CTRL, 1u << 8 | 0x10u);
    CHECK(one_violation());
    dmadev_shape(&dev, 3u, 8u, 1u);
    CHECK(one_violation());
    dmadev_shape(&dev, 4u, 2u, 2u);
    CHECK(kw_sim_violations == 0u && dmadev_feed(&dev, data, 5u) == 2u && kw_reg_read32(DEV) == 0x04030201u);
    dmadev_error(&dev);
    CHECK(kw_sim_irq_level(5u) == 1 && kw_reg_read32(DEV + DMADEV_STATUS) == DMADEV_STATUS_ERR);
    kw_reg_write32(DEV + DMADEV_STATUS, DMADEV_STATUS_ERR);
    CHECK(kw_sim_irq_level(5u) == 0 && kw_sim_violations == 0u);
}

static void test_ram(void)
{
    world();
    CHECK(kw_reg_read32(RAM) == 0x5A5A5A5Au && kw_reg_read8(RAM + RAM_MODEL_SIZE - 1u) == 0x5Au);
    kw_reg_write32(RAM + 8u, 0x11223344u);
    kw_reg_write8(RAM + 9u, 0x99u);
    CHECK(kw_reg_read16(RAM + 8u) == 0x9944u && ram.nwritten == 5u && ram.nread == 7u && kw_sim_violations == 0u);
    (void)kw_reg_read32(RAM + RAM_MODEL_SIZE);
    CHECK(one_violation());
    kw_reg_write32(RAM + RAM_MODEL_SIZE, 0u);
    CHECK(one_violation() && ram.nwritten == 5u);
}

static uint32_t ch_reg(uint32_t n, uint32_t reg) { return DMA + SIMDMA_CH(n) + reg; }

static void program(uint32_t n, uint32_t from, uint32_t to, uint32_t units, uint32_t ctrl)
{
    kw_reg_write32(ch_reg(n, SIMDMA_CH_SRC), from);
    kw_reg_write32(ch_reg(n, SIMDMA_CH_DST), to);
    kw_reg_write32(ch_reg(n, SIMDMA_CH_LEFT), units);
    kw_reg_write32(ch_reg(n, SIMDMA_CH_CTRL), ctrl);
    kw_reg_write32(ch_reg(n, SIMDMA_CH_CMD), SIMDMA_CMD_START);
}

static void test_simdma(void)
{
    const uint32_t copy = 2u << 2 | SIMDMA_CTRL_SRC_INC | SIMDMA_CTRL_DST_INC | 4u << 8;
    const uint32_t receive = 2u | 1u << 2 | SIMDMA_CTRL_DST_INC | 4u << 8;      /* 16-bit units from request 0
         * 요청 0부터 16비트 단위를 쓴다. */
    static KW_DMA_BUF(from, 64);
    static KW_DMA_BUF(to, 64);
    uint32_t src = 0u, dst = 0u, i;

    world();
    for (i = 0; i < 64u; i++)
        from[i] = (uint8_t)(i + 1u);
    CHECK(kw_dma_map(from, 64u, KW_DMA_TO_DEVICE, &src) == KW_OK && kw_dma_map(to, 64u, KW_DMA_FROM_DEVICE, &dst) == KW_OK);
    CHECK(kw_reg_read32(DMA + SIMDMA_CAPS) == (4u | 0x1Fu << 8 | 64u << 16));
    program(0u, src, dst, 16u, copy);
    CHECK(one_violation());                             /* the controller is off / 컨트롤러가 꺼졌다. */
    kw_reg_write32(ch_reg(0u, SIMDMA_CH_CMD), SIMDMA_CMD_ABORT);
    kw_reg_write32(DMA + SIMDMA_CONF, SIMDMA_CONF_ON);

    /* a copy, a budget, what is left
     * 복사와 허용량, 잔여량 */
    simdma_budget(&dma, 5u);
    program(1u, src, dst, 16u, copy);
    kw_sim_time_advance(1u);
    CHECK(kw_reg_read32(ch_reg(1u, SIMDMA_CH_LEFT)) == 11u && kw_reg_read32(DMA + SIMDMA_ACTIVE) == 2u);
    CHECK(kw_sim_irq_level(6u) == 0);
    kw_reg_write32(ch_reg(1u, SIMDMA_CH_SRC), src);
    CHECK(one_violation());                             /* it runs / 실행 중이다. */
    kw_reg_write32(ch_reg(1u, SIMDMA_CH_CMD), SIMDMA_CMD_START);
    CHECK(one_violation() && dma.overruns == 1u);
    kw_reg_write32(DMA + SIMDMA_CONF, 0u);
    CHECK(one_violation());
    kw_reg_write32(DMA + SIMDMA_CONF, SIMDMA_CONF_ON);
    simdma_budget(&dma, ~0u);
    kw_sim_time_advance(1u);
    CHECK(kw_reg_read32(DMA + SIMDMA_DONE) == 2u && kw_reg_read32(DMA + SIMDMA_ACTIVE) == 0u && kw_sim_irq_level(6u) == 1);
    kw_reg_write32(DMA + SIMDMA_DONE, 2u);
    CHECK(kw_sim_irq_level(6u) == 0 && kw_sim_violations == 0u);

    /* paced: nothing without a request, whole bursts, then single units
     * 요청에 맞춰 동작한다. 요청 없이는 옮기지 않고 버스트 전체를 처리한 뒤 단일 단위로 옮긴다. */
    dmadev_requests(&dev, 1, 0);
    program(2u, DEV, dst, 6u, receive);
    kw_sim_time_advance(1u);
    CHECK(dmadev_feed(&dev, from, 3u) == 3u);
    kw_sim_time_advance(1u);
    CHECK(kw_reg_read32(ch_reg(2u, SIMDMA_CH_LEFT)) == 6u);
    CHECK(dmadev_feed(&dev, from + 6, 2u) == 2u);
    kw_sim_time_advance(1u);
    CHECK(kw_reg_read32(ch_reg(2u, SIMDMA_CH_LEFT)) == 1u && dmadev_count(&dev, DMADEV_READS) == 5u);
    /* an abort that is not confirmed goes on
     * 중단이 확인되지 않으면 계속 진행한다. */
    simdma_stuck(&dma, 1);
    kw_reg_write32(ch_reg(2u, SIMDMA_CH_CMD), SIMDMA_CMD_ABORT);
    kw_sim_time_advance(1u);
    CHECK(kw_reg_read32(DMA + SIMDMA_ACTIVE) == 4u);
    simdma_stuck(&dma, 0);
    kw_sim_time_advance(1u);
    CHECK(kw_reg_read32(DMA + SIMDMA_ACTIVE) == 0u && kw_reg_read32(DMA + SIMDMA_DONE) == 0u && kw_sim_violations == 0u);

    /* memory that is not mapped: a bus error, and a violation of the bus
     * 매핑되지 않은 메모리에 접근하면 버스 오류와 버스 위반이 발생한다. */
    kw_dma_unmap(to, 64u, KW_DMA_FROM_DEVICE, dst);
    CHECK(memcmp(to, from, 10u) == 0 && to[10] == from[10]);
    program(3u, src, dst, 16u, copy);
    kw_sim_time_advance(1u);
    CHECK(one_violation() && kw_reg_read32(DMA + SIMDMA_ERR) == 8u && kw_reg_read32(DMA + SIMDMA_ACTIVE) == 0u);
    /* bad descriptions
     * 잘못된 설명 */
    program(0u, src + 2u, dst, 4u, copy);
    CHECK(one_violation());
    kw_reg_write32(ch_reg(0u, SIMDMA_CH_CMD), SIMDMA_CMD_ABORT);
    program(0u, src, dst, 4u, copy | 3u << 2);          /* units of 8 bytes on a 32-bit bus
                                                         * 32비트 버스에 8바이트 단위를 쓴다. */
    CHECK(one_violation());
    kw_reg_write32(ch_reg(0u, SIMDMA_CH_CMD), SIMDMA_CMD_ABORT);
    kw_reg_write16(DMA + SIMDMA_CONF, 1u);
    CHECK(one_violation());
    (void)kw_reg_read32(ch_reg(4u, SIMDMA_CH_SRC));     /* no such channel / 해당 채널이 없다. */
    CHECK(one_violation());
    kw_dma_unmap(from, 64u, KW_DMA_TO_DEVICE, src);
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
}

int main(void)
{
    test_dmadev();
    test_ram();
    test_simdma();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
