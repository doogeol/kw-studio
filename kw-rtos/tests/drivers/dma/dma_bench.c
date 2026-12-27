/* The common part of the bench. See dma_bench.h.
 * 테스트 환경의 공통 부분. dma_bench.h 참고 */
#include <string.h>
#include <kw/device.h>
#include <kw/drv_arch.h>
#include "devicetree_generated.h"
#include "dma_bench.h"
#include "dmatest.h"

struct dma_bench_caps dma_bench_caps;
struct dmadev_model dma_bench_dev;

static uint32_t fail_bus, fail_len, written, refused;
static struct { uint32_t base, size; } closed[8];
static uint32_t nclosed, trespasses;

/* ---- accesses of the controller to the bus ----
 * 컨트롤러의 버스 접근 */
static int fails(void *host, uint32_t addr, uint32_t len)
{
    uint32_t i;

    for (i = 0; i < nclosed; i++)
        if (addr - closed[i].base < closed[i].size || closed[i].base - addr < len) {
            trespasses++;
            kw_sim_host_env.violation(host, "dma_bench: the controller reaches a closed register block", addr, len);
            return 1;
        }
    return fail_len != 0u && addr < fail_bus + fail_len && fail_bus < addr + len;
}

static int count(int r, uint32_t bytes)
{
    if (r < 0)
        refused++;
    else
        written += bytes;
    return r;
}

static uint64_t env_now(void *host) { return kw_sim_host_env.now_us(host); }
static void env_irq(void *host, uint32_t line, int level) { kw_sim_host_env.irq_set(host, line, level); }
static void env_violation(void *host, const char *what, uint32_t a, uint32_t b) { kw_sim_host_env.violation(host, what, a, b); }
static void env_req_set(void *host, uint32_t req, int level) { kw_sim_host_env.req_set(host, req, level); }
static int env_req_get(void *host, uint32_t req) { return kw_sim_host_env.req_get(host, req); }

static int env_mem_read(void *host, uint32_t addr, void *buf, uint32_t len)
{
    return fails(host, addr, len) ? -1 : count(kw_sim_host_env.mem_read(host, addr, buf, len), 0u);
}

static int env_mem_write(void *host, uint32_t addr, const void *buf, uint32_t len)
{
    return fails(host, addr, len) ? -1 : count(kw_sim_host_env.mem_write(host, addr, buf, len), len);
}

static int env_master_read(void *host, uint32_t addr, uint32_t width, uint32_t *value)
{
    *value = 0u;
    return fails(host, addr, width) ? -1 : count(kw_sim_host_env.master_read(host, addr, width, value), 0u);
}

/* Registers other than those of the peripheral, such as the memory for channel contexts, are no destination of a transfer.
 * 채널 문맥 메모리 등 주변 장치 레지스터 이외의 레지스터는 전송 목적지가 아니다. */
static int env_master_write(void *host, uint32_t addr, uint32_t width, uint32_t value)
{
    int data = addr >= 0x80000000u || (addr >= KW_DT_DMADEV0_REG_BASE && addr < KW_DT_DMADEV0_REG_BASE + DMADEV_SIZE);

    return fails(host, addr, width) ? -1 : count(kw_sim_host_env.master_write(host, addr, width, value), data ? width : 0u);
}

const struct kw_sim_env dma_bench_env = {
    NULL, env_now, env_irq, env_mem_read, env_mem_write, env_violation, env_master_read, env_master_write, env_req_set, env_req_get
};

void dma_bench_fail(uint32_t bus, uint32_t len) { fail_bus = bus; fail_len = len; }
uint32_t dma_bench_written(void) { return written; }
void dma_bench_mark(void) { written = 0u; }
uint32_t dma_bench_refused(void) { return refused; }
uint32_t dma_bench_trespasses(void) { return trespasses; }
void dma_bench_closed(uint32_t base, uint32_t size)
{
    if (nclosed == sizeof closed / sizeof closed[0]) {
        kw_sim_violation("dma_bench: too many closed blocks", base, size);
        return;
    }
    closed[nclosed].base = base;
    closed[nclosed++].size = size;
}

/* ---- accesses of the CPU to the controller ----
 * CPU의 컨트롤러 접근 */
static const struct kw_sim_model_ops *real_ops;
static uint32_t accesses, writes, fault_at;
static enum dma_bench_fault fault;

static int faulty(void) { return ++accesses >= fault_at && fault != DMA_FAULT_NONE; }

static uint32_t rd(void *model, uint32_t off, uint32_t width)
{
    uint32_t v = real_ops->read(model, off, width);

    if (!faulty() || fault == DMA_FAULT_DEAF)
        return v;
    return fault == DMA_FAULT_ZEROS ? 0u : fault == DMA_FAULT_ONES ? 0xFFFFFFFFu : 0x12345678u ^ off;
}

static void wr(void *model, uint32_t off, uint32_t width, uint32_t v)
{
    writes++;
    if (!faulty() || fault != DMA_FAULT_DEAF)
        real_ops->write(model, off, width, v);
}

static void tick(void *model)
{
    if (real_ops->tick != NULL)
        real_ops->tick(model);
}

void dma_bench_fault(enum dma_bench_fault what, uint32_t n)
{
    fault = what;
    fault_at = n;
    accesses = writes = 0u;
}
uint32_t dma_bench_accesses(void) { return accesses; }
uint32_t dma_bench_writes(void) { return writes; }

/* ---- the world ----
 * 시뮬레이션 환경 */
static void place(struct kw_sim_region *r)
{
    if (kw_sim_bus_map(r) != KW_OK)
        kw_sim_violation("dma_bench: a region that the bus refuses", r->base, r->size);
}

void dma_bench_map(uintptr_t base, uint32_t size, const struct kw_sim_model_ops *ops, void *model)
{
    static const struct kw_sim_model_ops wrapper = { rd, wr, tick };
    static struct kw_sim_region region;

    real_ops = ops;
    region = (struct kw_sim_region){ base, size, &wrapper, model, "dma0" };
    place(&region);
}

void dma_bench_begin(uint32_t data_size, uint32_t rx, uint32_t tx)
{
    static struct kw_sim_region region;
    struct kw_sim_model_cfg cfg = { .irq = { KW_DT_DMATEST0_IRQ }, .param = { 4u, DMATEST_DEPTH, 1u, rx, tx } };
    uint32_t i;

    kw_sim_bus_reset();
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
    memset(kw_dev_dma0.data, 0, data_size);
    memset(kw_dev_dmatest0.data, 0, sizeof(struct dmatest_data));
    fail_len = 0u;
    written = refused = nclosed = trespasses = 0u;
    dmadev_model_init(&dma_bench_dev, &kw_sim_host_env, &cfg);
    region = (struct kw_sim_region){ KW_DT_DMADEV0_REG_BASE, KW_DT_DMADEV0_REG_SIZE, &dmadev_model_ops, &dma_bench_dev, "dmadev0" };
    place(&region);
}

void dma_bench_probe(void)
{
    (void)kw_dev_init(0);
    (void)kw_dev_init(1);
}

int dma_bench_line(void)
{
    uint32_t line;
    int high = 0;

    for (line = 0; line < KW_DT_NUM_IRQS; line++)
        if (kw_irq_devs[line] == &kw_dev_dma0)
            high |= kw_sim_irq_level(line);
    return high;
}

void dma_bench_hold(int on)
{
    uint32_t line;

    for (line = 0; line < KW_DT_NUM_IRQS; line++) {
        if (kw_irq_devs[line] != &kw_dev_dma0)
            continue;
        if (on)
            kw_arch_irq_disable(line);
        else
            (void)kw_arch_irq_enable(line, 2u);
    }
}
