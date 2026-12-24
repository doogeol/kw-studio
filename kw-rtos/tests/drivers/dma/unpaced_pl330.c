/* Negative control for the DMA-330: a peripheral that raises burst requests only, although neither the devicetree
 * (arm,pl330-periph-burst) nor the consumer (a burst of 1) says so. Then no request paces the transfer behind its first unit:
 * DMAWFP single passes at a burst request and leaves it standing. The model has to show that as reads of an empty FIFO. If it
 * does not, the suite cannot see that a driver chose the wrong form of the peripheral instructions.
 *
 * The area expects a failed check: the reads without a request. Whatever else goes wrong is no failure here, so that it
 * cannot pass for the one that is meant. */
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
    /* the same peripheral as it should be: 10 units arrive, 10 are taken */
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
