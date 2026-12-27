/* The cases of the synthetic controller alone: what the class core does with answers that a well-behaved driver never gives.
 * 모의 컨트롤러 전용 테스트다. 정상적인 드라이버라면 반환하지 않을 응답을 클래스 코어가 어떻게 처리하는지 확인한다. */
#include "dma_suite.h"
#include "simdma.h"

/* A stale report: the cause is cleared and nobody is called. The handler says once that there was work, which the stop has done.
 * 오래된 보고다. 원인을 지우고 콜백은 호출하지 않는다. 정지 절차에서 처리한 일이 있었다고 핸들러가 한 번 알린다. */
static void test_stale(void)
{
    struct suite_bus b;
    const uint32_t chan = dma_bench_caps.mem_chan;

    fresh(0u, 0u);
    claim(chan, 0u);
    b = map_both(64u);
    dma_bench_hold(1);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 0u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(kw_dma_stop(DMA, chan, NULL) == KW_OK && DMA->drv->isr(DMA) == 1 && DMA->drv->isr(DMA) == 0 && cb.calls == 0u);
    dma_bench_hold(0);
    unmap_both(&b);
    CHECK(kw_irq_spurious == 0u);
    finish();
}

/* Two channels at once: each has its own end, and the stop of one leaves the other alone.
 * 두 채널이 동시에 동작한다. 각자 전송을 끝내며 한쪽을 정지해도 다른 쪽에는 영향이 없다. */
static void test_two(void)
{
    struct suite_bus b;
    struct kw_dma_xfer x;
    uint32_t left = 0u, chan, last = dma_bench_caps.nchan - 1u;

    fresh(0u, 0u);
    claim(0u, 0u);
    claim(last, 0u);
    b = map_both(512u);
    dma_bench_step(0u);
    for (chan = 0u; chan <= last; chan += last) {
        x = (struct kw_dma_xfer){ .src = b.src + (chan ? 256u : 0u), .dst = b.dst + (chan ? 256u : 0u), .len = 256u, .width = 4u };
        CHECK(kw_dma_start(DMA, chan, &x) == KW_OK);
    }
    CHECK(kw_dma_busy(DMA->data) == 1);
    CHECK(kw_dma_stop(DMA, 0u, &left) == KW_OK && left == 256u && kw_dma_status(DMA, last, NULL) == KW_DMA_BUSY);
    CHECK(kw_dma_busy(DMA->data) == 1);
    dma_bench_run();
    CHECK(cb.calls == 1u && kw_dma_status(DMA, last, NULL) == KW_OK && kw_dma_busy(DMA->data) == 0);
    unmap_both(&b);
    CHECK(dst[0] == EMPTY && dst[255] == EMPTY && dst[256] == src[256] && dst[511] == src[511]);
    finish();
}

/* The request number is checked by the driver, and only where it means something.
 * 드라이버는 요청 번호에 의미가 있을 때만 검사한다. */
static void test_request_number(void)
{
    const uint32_t chan = dma_bench_caps.dev_chan;
    struct suite_bus b;

    fresh(0u, 0u);
    claim(chan, 16u);
    b = map_both(64u);
    CHECK(launch(chan, KW_DMA_DEV_TO_MEM, &b, 4u, 1u, 0u) == KW_EINVAL && kw_dma_status(DMA, chan, NULL) == KW_OK);
    CHECK(launch(chan, KW_DMA_MEM_TO_MEM, &b, 4u, 1u, 0u) == KW_OK);
    dma_bench_run();
    CHECK(cb.calls == 1u);
    unmap_both(&b);
    finish();
}

void dma_bench_extra(void)
{
    test_stale();
    test_two();
    test_request_number();
}
