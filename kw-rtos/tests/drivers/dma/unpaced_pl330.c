/* Negative control for the DMA-330: a peripheral that raises burst requests only, although neither the devicetree
 * (arm,pl330-periph-burst) nor the consumer (a burst of 1) says so. Then no request paces the transfer behind its first unit:
 * DMAWFP single passes at a burst request and leaves it standing. The model has to show that as reads of an empty FIFO. If it
 * does not, the suite cannot see that a driver chose the wrong form of the peripheral instructions.
 *
 * The area expects a failed check: the reads without a request. Whatever else goes wrong is no failure here, so that it
 * cannot pass for the one that is meant.
 * DMA-330의 음성 대조군이다. devicetree(arm,pl330-periph-burst)와 사용자(버스트 크기 1) 모두 지정하지 않았는데 주변 장치가
 * 버스트 요청만 보낸다. 그러면 첫 단위 뒤에는 요청에 맞춰 전송하지 않는다. DMAWFP single이 버스트 요청을 통과시키고 그 요청을
 * 그대로 남기기 때문이다. 모델에는 빈 FIFO를 읽는 동작으로 나타나야 한다. 그렇지 않으면 드라이버가 주변 장치 명령어 형식을
 * 잘못 골라도 테스트가 잡아내지 못한다. 이 영역은 요청 없이 읽어서 검사가 실패하기를 기대한다. 다른 오류를 의도한 실패로
 * 오인하지 않도록 여기서는 다른 문제를 실패로 세지 않는다. */
#include <stdio.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include "devicetree_generated.h"
#include "bench_pl330.h"
#include "dma_bench.h"
#include "dmatest.h"
#include "kw_stub_kernel.h"

static int summary(const char *what, uint32_t unpaced)
{
    printf("%s\n%d cores, 1 checks, %d failures\n", what, KW_CFG_NUM_CORES, unpaced != 0u);
    return unpaced != 0u;
}

int main(void)
{
    static KW_DMA_BUF(buf, 256);
    struct kw_dma_xfer x = { .src = KW_DT_DMADEV0_REG_BASE + DMADEV_DATA, .len = sizeof buf, .dir = KW_DMA_DEV_TO_MEM,
                             .width = 4u, .burst = 1u };
    uint32_t chan, unpaced;

    dmatest_claims = 0u;
    dma_bench_reset(0u);
    kw_stub_reset();
    kw_stub_start();
    chan = dma_bench_caps.dev_chan;
    if (kw_dma_request(&kw_dev_dma0, chan, dma_bench_caps.dev_req, NULL, NULL) != KW_OK ||
        kw_dma_map(buf, sizeof buf, KW_DMA_FROM_DEVICE, &x.dst) != KW_OK || kw_dma_start(&kw_dev_dma0, chan, &x) != KW_OK)
        return summary("the transfer has not started", 0u);
    /* the same peripheral as it should be: 10 units arrive, 10 are taken
     * 같은 주변 장치가 정상 동작한다. 10단위가 도착하고 10단위를 가져간다. */
    dmadev_requests(&dma_bench_dev, 1, 0);
    (void)dmadev_feed(&dma_bench_dev, (const uint8_t[40]){ 1 }, 10u);
    dma_bench_run();
    if (dma_bench_written() != 40u || kw_sim_violations != 0u || kw_dma_stop(&kw_dev_dma0, chan, NULL) != KW_OK)
        return summary("a peripheral with single requests is not served as it should be", 0u);
    bench_pl330.burst_only = 1u;
    if (kw_dma_start(&kw_dev_dma0, chan, &x) != KW_OK)
        return summary("the second transfer has not started", 0u);
    (void)dmadev_feed(&dma_bench_dev, (const uint8_t[40]){ 1 }, 10u);
    dma_bench_run();
    unpaced = dmadev_count(&dma_bench_dev, DMADEV_UNPACED);
    return summary(kw_sim_last_violation(), kw_sim_violations >= unpaced ? unpaced : 0u);
}
