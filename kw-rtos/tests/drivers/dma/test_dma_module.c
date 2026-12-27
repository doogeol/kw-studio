/* A DMA controller whose driver arrives at run time, as a loadable module brings it: the class before, with and after the
 * driver. One host thread, virtual time.
 * 적재 가능한 모듈이 실행 중에 드라이버를 제공하는 DMA 컨트롤러다. 드라이버를 등록하기 전과 등록한 동안, 제거한 후의 클래스를
 * 검사한다. 호스트 스레드 하나와 가상 시간을 쓴다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include "devicetree_generated.h"
#include <kw/dtcfg/simdma.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "simdma.h"
#include "simdma_model.h"

extern const struct kw_driver kw_drv_simdma;

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DMA (&kw_dev_dma0)
static struct simdma_model model;
static uint32_t calls;
static void done(void *arg, int status) { (void)arg; calls += status == KW_OK; }

static void world(void)
{
    static const struct kw_sim_region region = { KW_DT_DMA0_REG_BASE, KW_DT_DMA0_REG_SIZE, &simdma_model_ops, &model, "dma0" };
    const struct kw_sim_model_cfg cfg = { .irq = { KW_DT_DMA0_IRQ }, .param = { 8u, 0x1Fu, 64u, 1u, 0u } };

    kw_sim_bus_reset();
    kw_stub_reset();
    simdma_model_init(&model, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&region) == KW_OK);
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);
}

/* Nobody serves the controller: every call answers, and no table is missed.
 * 컨트롤러에 드라이버가 없다. 모든 호출이 응답하며 테이블을 빠뜨리지 않는다. */
static void no_driver(void)
{
    CHECK(DMA->drv == NULL && !kw_dev_is_ready(DMA) && kw_dma_request(DMA, 0u, 0u, done, NULL) == KW_ENODEV);
    CHECK(kw_dma_poll(DMA) == 0 && kw_dma_purge(1u, ~(uintptr_t)0) == 0u && DMA->state->refs == 0u);
    CHECK(kw_dev_dma1.drv == NULL && kw_dev_dma1.data == NULL && kw_dma_poll(&kw_dev_dma1) == 0);
}

static void copy(uint32_t chan)
{
    static KW_DMA_BUF(from, 64);
    static KW_DMA_BUF(to, 64);
    struct kw_dma_xfer x = { .len = 64u, .width = 4u };

    memset(from, 0x35, 64u);
    memset(to, 0, 64u);
    calls = 0u;
    CHECK(kw_dma_map(from, 64u, KW_DMA_TO_DEVICE, &x.src) == KW_OK && kw_dma_map(to, 64u, KW_DMA_FROM_DEVICE, &x.dst) == KW_OK);
    CHECK(kw_dma_start(DMA, chan, &x) == KW_OK);
    kw_sim_time_advance(10u);
    CHECK(calls == 1u && kw_dma_stop(DMA, chan, NULL) == KW_OK);
    kw_dma_unmap(from, 64u, KW_DMA_TO_DEVICE, x.src);
    kw_dma_unmap(to, 64u, KW_DMA_FROM_DEVICE, x.dst);
    CHECK(memcmp(from, to, 64u) == 0);
}

int main(void)
{
    static const struct kw_dma_ops short_table = { .start = NULL };
    struct kw_driver incomplete = kw_drv_simdma;
    static uint32_t module[2];
    const uintptr_t lo = (uintptr_t)module, hi = lo + sizeof module;

    world();
    no_driver();
    CHECK(kw_dma_burst(DMA, 4u, 16u) == 1u);
    incomplete.api = &short_table;                      /* the operations are mandatory / 연산은 필수다. */
    CHECK(kw_dma_driver_register(&incomplete, KW_DT_COMPAT_SIMDMA) == KW_EINVAL);
    no_driver();
    CHECK(kw_dma_driver_register(&kw_drv_simdma, KW_DT_COMPAT_SIMDMA + 2u) == KW_ENODEV);

    CHECK(kw_dma_driver_register(&kw_drv_simdma, KW_DT_COMPAT_SIMDMA) == KW_OK && kw_dev_is_ready(DMA));
    CHECK(kw_dma_burst(DMA, 4u, 16u) == 16u && kw_dma_request(DMA, 2u, 0u, done, NULL) == KW_OK);
    copy(2u);
    /* a claimed channel keeps the driver, a released one does not
     * 채널을 확보하면 드라이버가 유지되고 반납하면 더는 유지되지 않는다. */
    CHECK(kw_driver_unregister(&kw_drv_simdma) == KW_EBUSY && kw_dev_is_ready(DMA));
    CHECK(kw_dma_request(DMA, 3u, 0u, done, &module[1]) == KW_OK && kw_dma_release(DMA, 2u) == KW_OK);
    CHECK(kw_driver_unregister(&kw_drv_simdma) == KW_EBUSY && kw_dma_purge(lo, hi) == 1u);
    CHECK(kw_driver_unregister(&kw_drv_simdma) == KW_OK);
    no_driver();
    /* the next driver finds free channels
     * 다음 드라이버가 빈 채널을 찾는다. */
    CHECK(kw_dma_driver_register(&kw_drv_simdma, KW_DT_COMPAT_SIMDMA) == KW_OK);
    CHECK(kw_dma_request(DMA, 2u, 0u, done, NULL) == KW_OK && kw_dma_request(DMA, 3u, 0u, done, NULL) == KW_OK);
    copy(3u);
    CHECK(kw_dma_release(DMA, 2u) == KW_OK && kw_dma_release(DMA, 3u) == KW_OK);
    CHECK(kw_driver_unregister(&kw_drv_simdma) == KW_OK && kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
