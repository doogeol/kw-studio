/* The controllers of spi.overlay.dts on the simulated bus.
 * 모의 버스에 연결한 spi.overlay.dts의 컨트롤러들 */
#include <string.h>
#include "kw_sim_bus.h"
#include "spi/xspi.h"
#include "spi_world.h"
#if SPI_WORLD_Q
#include "spi/xqspi.h"
#endif

struct xspi_model spi_hw[4];
struct xqspi_model spi_q[4];
static const struct kw_device *const buses[4] = { &kw_dev_spi0, &kw_dev_spi1, &kw_dev_spi2, &kw_dev_spi3 };

void spi_world_attach(uint32_t i, uint32_t cs, struct spi_slave *s)
{
    if (SPI_WORLD_IS_Q(i))
        xqspi_model_attach(&spi_q[i], cs, s);
    else
        xspi_model_attach(&spi_hw[i], cs, s);
}
void spi_world_close(uint32_t i, uint32_t lines)
{
    spi_hw[i].closed = spi_q[i].closed = lines;             /* one of the two is idle / 둘 중 하나는 유휴 상태다. */
}
void spi_world_kill0(void *arg)
{
    (void)arg;
    if (SPI_WORLD_IS_Q(0))
        xqspi_model_kill(&spi_q[0]);
    else
        xspi_model_kill(&spi_hw[0]);
}
void spi_world_freeze0(void *arg)
{
    (void)arg;
    if (SPI_WORLD_IS_Q(0))
        xqspi_model_freeze(&spi_q[0]);
    else
        xspi_model_freeze(&spi_hw[0]);
}
void spi_world_forget(uint32_t i)
{
#if SPI_WORLD_Q
    if (SPI_WORLD_IS_Q(i)) {
        memset(buses[i]->data, 0, sizeof(struct xqspi_data));
        return;
    }
#endif
    memset(buses[i]->data, 0, sizeof(struct xspi_data));
}

#if KW_DT_CLASS_DMA > 0
/* The DMA controller: SPI_WORLD_DMA is 80 (PL080), 250 (DMA-250) or 330 (DMA-330), as the overlay behind spi.overlay.dts. Its
 * models have one shape but for the names.
 * DMA 컨트롤러는 spi.overlay.dts 뒤의 오버레이에 따라 SPI_WORLD_DMA를 80(PL080), 250(DMA-250), 330(DMA-330) 중 하나로
 * 지정한다. 각 모델은 이름만 다르고 구조는 같다. */
#define REQ_LEVELS 8u                       /* the first level of the request lines / 요청 라인의 첫 번째 레벨 */
#if SPI_WORLD_DMA == 250
#include "dma/dma250.h"
#include "dma250_model.h"
#include <kw/dtcfg/dma250.h>
typedef struct dma250_model dma_model;
typedef struct dma250_data dma_data;
#define dma_model_ops   dma250_model_ops
#define dma_model_init  dma250_model_init
#define DMA_PARAMS      { 8u, 2u, 8u, 0u, REQ_LEVELS, 1u, 4u }      /* 8 channels with triggers, 32 bits, the context tied off
     * 트리거가 있는 채널 8개, 32비트, 컨텍스트 미연결 */
#elif SPI_WORLD_DMA == 330
#include "dma/pl330.h"
#include "pl330_model.h"
typedef struct pl330_model dma_model;
typedef struct pl330_data dma_data;
#define dma_model_ops   pl330_model_ops
#define dma_model_init  pl330_model_init
#define DMA_PARAMS      { PL330M_CR0(8u, 16u, 8u, 0u), PL330M_CRD(64u, 8u), 2u, REQ_LEVELS, 0u, 1u }
#else
#include "dma/pl080.h"
#include "pl080_model.h"
typedef struct pl080_model dma_model;
typedef struct pl080_data dma_data;
#define dma_model_ops   pl080_model_ops
#define dma_model_init  pl080_model_init
#define DMA_PARAMS      { 0x80u, REQ_LEVELS }
#endif

static dma_model dma_hw;
uint32_t spi_world_count[SPI_DMA_ACCESSES], spi_world_starts;
uint64_t spi_world_repair_at;
static uint32_t fail_at[SPI_DMA_ACCESSES];
static struct kw_sim_env dma_env;

/* The level + 1 (the parameter 0 of a model means "not wired") of the request of channel `chan`, cell 1 `req` of the devicetree.
 * The DMA-250 has a trigger input of its own for each side of a channel, the others have numbered lines; each input has two
 * levels, of which the first, "a whole burst can be served", is what the SPI controllers have.
 * chan 채널의 요청 레벨에 1을 더한 값이다. 모델 매개변수 0은 미연결을 뜻한다. req는 devicetree의 셀 1이다. DMA-250은 채널
 * 양쪽에 별도 트리거 입력이 있고 다른 컨트롤러는 번호가 붙은 라인을 쓴다. 입력마다 두 레벨이 있으며 SPI 컨트롤러는 버스트
 * 전체를 처리할 수 있다는 첫 번째 레벨을 쓴다. */
static uint32_t wire_of(uint32_t chan, uint32_t req, int transmit)
{
#if SPI_WORLD_DMA == 250
    (void)req;
    return REQ_LEVELS + 4u * chan + (transmit ? 2u : 0u) + 1u;
#else
    (void)chan; (void)transmit;
    return REQ_LEVELS + 2u * req + 1u;
#endif
}

#if SPI_WORLD_DMA == 250
static uint64_t progress(const dma_model *m) { return dma250_model_progress(m); }
void spi_world_no_stop(void) { dma250_model_stop_delay(&dma_hw, ~0u); }
void spi_world_stop_again(void) { dma250_model_stop_delay(&dma_hw, 1u); }
static int is_start(uint32_t off, uint32_t v) { return off >= 0x1000u && off < 0x1800u && (off & 0xFFu) == 0u && (v & 1u) != 0u; }
static int is_program(uint32_t addr) { (void)addr; return 0; }
uint32_t spi_world_burst(uint32_t depth) { return (((const struct dma250_cfg *)kw_dev_dma0.cfg)->flags & DMA250_F_TRIG_BLOCKS) != 0u ? depth / 2u : 1u; }
#elif SPI_WORLD_DMA == 330
static uint64_t progress(const dma_model *m) { return m->progress; }
void spi_world_no_stop(void) { pl330_stuck(&dma_hw, 1); }
void spi_world_stop_again(void) { pl330_stuck(&dma_hw, 0); }
static int is_start(uint32_t off, uint32_t v) { return off == 0xD04u && v == 0u && (dma_hw.dbg0 >> 16 & 0xFDu) == 0xA0u; }    /* DMAGO
     * DMAGO 명령 */
static int is_program(uint32_t addr)                /* a channel fetches its program with the same call as its data
                                                     * 채널은 프로그램과 데이터를 같은 호출로 가져온다. */
{
    const struct pl330_data *d = kw_dev_dma0.data;

    return d->prog_bus != 0u && addr - d->prog_bus < sizeof d->prog;
}
uint32_t spi_world_burst(uint32_t depth) { return depth / 2u; }
#else
static uint64_t progress(const dma_model *m) { return pl080_model_get(m, PL080_COUNT_PROGRESS); }
void spi_world_no_stop(void) { pl080_model_set(&dma_hw, PL080_KNOB_DISABLE_DELAY, ~0u); }
void spi_world_stop_again(void) { pl080_model_set(&dma_hw, PL080_KNOB_DISABLE_DELAY, 0u); }
static int is_start(uint32_t off, uint32_t v) { return off >= 0x100u && off < 0x200u && (off & 0x1Fu) == 0x10u && (v & 1u) != 0u; }
static int is_program(uint32_t addr) { (void)addr; return 0; }
uint32_t spi_world_burst(uint32_t depth) { return depth >= 8u ? depth / 2u : 1u; }        /* it has no burst of 2
     * 크기가 2인 버스트가 없다. */
#endif

void spi_world_fail(enum spi_world_access kind, uint32_t n)
{
    memset(fail_at, 0, sizeof fail_at);
    fail_at[kind] = n;
}
static int fails(enum spi_world_access kind)
{
    spi_world_count[kind]++;
    return fail_at[kind] != 0u && --fail_at[kind] == 0u;
}
/* The model reaches the data register as a bus master and memory by the other two calls.
 * 모델은 버스 마스터로 데이터 레지스터에 접근하고 나머지 두 호출로 메모리에 접근한다. */
static int master_read(void *host, uint32_t addr, uint32_t width, uint32_t *value)
{
    *value = 0u;
    return fails(SPI_DMA_RX_REG) ? -1 : kw_sim_host_env.master_read(host, addr, width, value);
}
static int master_write(void *host, uint32_t addr, uint32_t width, uint32_t value)
{
    return fails(SPI_DMA_TX_REG) ? -1 : kw_sim_host_env.master_write(host, addr, width, value);
}
static int mem_read(void *host, uint32_t addr, void *buf, uint32_t len)
{
    return !is_program(addr) && fails(SPI_DMA_TX_MEM) ? -1 : kw_sim_host_env.mem_read(host, addr, buf, len);
}
static int mem_write(void *host, uint32_t addr, const void *buf, uint32_t len)
{
    return fails(SPI_DMA_RX_MEM) ? -1 : kw_sim_host_env.mem_write(host, addr, buf, len);
}

/* A step of time for both sides of the request lines, in turns: a byte is on its way in while the one before is stored. One
 * after the other, each side would see the other stand still for the whole step.
 * 요청 라인 양쪽을 번갈아 한 단계씩 진행한다. 앞 바이트를 저장하는 동안 다음 바이트가 들어온다. 한쪽씩 순서대로 실행하면 한
 * 단계 내내 반대쪽이 멈춘 것처럼 보인다. */
static uint64_t moved(const dma_model *m)
{
    uint64_t n = progress(m);
    uint32_t i;

    for (i = 0; i < 4u; i++)
        n += spi_hw[i].bytes + spi_q[i].bytes;
    return n;
}
static void tick(void *model)
{
    uint32_t limit = 200000u, i;
    uint64_t before;

    if (kw_sim_host_env.now_us(kw_sim_host_env.host) >= spi_world_repair_at) {
        spi_hw[0].stop_after[0] = spi_hw[0].stop_after[1] = spi_q[0].stop_after[0] = spi_q[0].stop_after[1] = ~0u;
        spi_hw[0].hold[0] = spi_hw[0].hold[1] = 0u;
    }
    do {
        before = moved(model);
        for (i = 0; i < 4u; i++) {
            if (SPI_WORLD_IS_Q(i))
                xqspi_model_ops.tick(&spi_q[i]);
            else
                xspi_model_ops.tick(&spi_hw[i]);
        }
        dma_model_ops.tick(model);
    } while (moved(model) != before && --limit != 0u);
    if (limit == 0u)
        kw_sim_host_env.violation(kw_sim_host_env.host, "spi_world: the DMA controller does not come to an end", 0u, 0u);
}
static void dma_write(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    spi_world_starts += is_start(off, v);
    dma_model_ops.write(model, off, width, v);
}

void spi_world_unclaim(void)
{
    const uint32_t was = kw_dev_dma0.state->state;

    kw_dev_dma0.state->state = KW_DEV_STOPPING;         /* what the driver core does / 드라이버 코어가 하는 일 */
    if (((const struct kw_dma_ctlr *)kw_dev_dma0.data)->nchan != 0u)
        kw_dev_dma0.drv->remove(&kw_dev_dma0);          /* gives its own mapping back, if it has one
                                                         * 자체 매핑이 있으면 반납한다. */
    kw_dev_dma0.state->state = (uint8_t)was;
    memset(kw_dev_dma0.data, 0, sizeof(dma_data));
}

struct kw_spi_dma *spi_world_dma(uint32_t i)
{
#if SPI_WORLD_Q
    if (SPI_WORLD_IS_Q(i))
        return &((struct xqspi_data *)buses[i]->data)->dma;
#endif
#if XSPI_ANY_DMA
    return &((struct xspi_data *)buses[i]->data)->dma;
#else
    return NULL;
#endif
}

static void map_dma(void)
{
    static struct kw_sim_model_ops ops;
    static struct kw_sim_region r;
    const struct kw_sim_model_cfg cfg = { .irq = { KW_DT_DMA0_IRQ }, .param = DMA_PARAMS };

    ops = (struct kw_sim_model_ops){ dma_model_ops.read, dma_write, tick };
    dma_env = kw_sim_host_env;
    dma_env.master_read = master_read;
    dma_env.master_write = master_write;
    dma_env.mem_read = mem_read;
    dma_env.mem_write = mem_write;
    memset(fail_at, 0, sizeof fail_at);
    memset(spi_world_count, 0, sizeof spi_world_count);
    spi_world_starts = 0u;
    spi_world_repair_at = ~(uint64_t)0;
    memset(kw_dev_dma0.data, 0, sizeof(dma_data));
    memset(kw_dev_dma0.state, 0, sizeof *kw_dev_dma0.state);
    dma_model_init(&dma_hw, &dma_env, &cfg);
    r = (struct kw_sim_region){ KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE, &ops, &dma_hw, "dma0" };
    if (kw_sim_bus_map(&r) != KW_OK)
        kw_sim_violation("spi_world: cannot map the DMA controller", r.base, 0);
}
#endif

/* The interrupt line of a controller that has one; it is 0 for an xspi.
 * 컨트롤러에 인터럽트 라인이 있으면 그 번호를 쓴다. xspi는 0이다. */
static uint32_t irq_of(uint32_t i)
{
#ifdef KW_DT_SPI0_IRQ
    if (i == 0u)
        return KW_DT_SPI0_IRQ;
#endif
#ifdef KW_DT_SPI1_IRQ
    if (i == 1u)
        return KW_DT_SPI1_IRQ;
#endif
#ifdef KW_DT_SPI3_IRQ
    if (i == 3u)
        return KW_DT_SPI3_IRQ;
#endif
    (void)i;
    return 0u;
}

void spi_world_map(const struct kw_sim_env *env)
{
    static const uintptr_t base[4] = { KW_DT_SPI0_REG_BASE, KW_DT_SPI1_REG_BASE, KW_DT_SPI2_REG_BASE, KW_DT_SPI3_REG_BASE };
    static const char *const name[4] = { "spi0", "spi1", "spi2", "spi3" };
    static struct kw_sim_model_ops ops[2];              /* of an xspi, of an xqspi / 각각 xspi와 xqspi의 값 */
    static struct kw_sim_region r[4];
    uint32_t i, q;

    ops[0] = xspi_model_ops;
    ops[1] = xqspi_model_ops;
#if KW_DT_CLASS_DMA > 0
    ops[0].tick = ops[1].tick = NULL;                   /* the DMA controller gives them their time
                                                         * DMA 컨트롤러가 이들의 시간을 진행한다. */
    map_dma();
#endif
    memset(spi_hw, 0, sizeof spi_hw);
    memset(spi_q, 0, sizeof spi_q);
    for (i = 0; i < 4u; i++) {
        struct kw_sim_model_cfg cfg = { .irq = { irq_of(i) },
                                        .param = { SPI_WORLD_HZ, i == 0u ? SPI_WORLD_LINES : i == 1u ? 1u : 4u,
                                                   i == 0u ? SPI_WORLD_DEPTH : 0u, i == 0u && SPI_WORLD_DEPTH != 16u } };

        q = SPI_WORLD_IS_Q(i);
#if KW_DT_CLASS_DMA > 0
        if (i != 2u) {                                  /* the channels and request lines of spi_dmas.dtsi
                                                         * spi_dmas.dtsi의 채널과 요청 라인 */
            uint32_t n = 2u * (i == 3u ? 2u : i);

            cfg.param[4] = wire_of(n, 4u + n, 0);
            cfg.param[5] = q != 0u ? wire_of(n, 4u + n, 1) : wire_of(n + 1u, 5u + n, 1);
        }
#endif
        if (q != 0u)
            xqspi_model_init(&spi_q[i], env, &cfg);
        else
            xspi_model_init(&spi_hw[i], env, &cfg);
        r[i] = (struct kw_sim_region){ base[i], q != 0u ? XQSPI_MODEL_SIZE : XSPI_MODEL_SIZE, &ops[q], q != 0u ? (void *)&spi_q[i] : (void *)&spi_hw[i], name[i] };
        if (kw_sim_bus_map(&r[i]) != KW_OK)
            kw_sim_violation("spi_world: cannot map a model", base[i], i);
    }
}
