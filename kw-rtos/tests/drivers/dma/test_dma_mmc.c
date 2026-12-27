/* A channel whose device side is a register of an eMMC host could send commands past every storage guard: kw_dma_start() refuses it,
 * for the host that is in use and for a second controller whose node is disabled. On the synthetic controller, which moves nothing
 * here, so that a transfer that starts is seen by its answer.
 * 장치 쪽이 eMMC 호스트 레지스터인 채널은 모든 저장 장치 보호 검사를 우회해 명령을 보낼 수 있다. kw_dma_start()는 사용 중인
 * 호스트와 노드가 비활성화된 두 번째 컨트롤러 모두에서 이를 거부한다. 여기서는 모의 컨트롤러가 데이터를 옮기지 않으므로
 * 반환값으로 전송 시작 여부를 확인한다. */
#include <stdio.h>
#include <string.h>
#include <kw/dma_map.h>
#include <kw/guard.h>
#include "dma_bench.h"
#include "devicetree_generated.h"
#include "kw_stub_kernel.h"
#include <kw/drivers/dma.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define DMA  (&kw_dev_dma0)
#define CHAN ((uint32_t)dma_bench_caps.dev_chan)

static uint8_t buf[64] __attribute__((aligned(64)));

static void start(uint32_t reg, uint32_t width, enum kw_dma_dir dir, int good)
{
    struct kw_dma_xfer x = { .len = 16, .width = (uint8_t)width, .burst = 1, .dir = dir == KW_DMA_TO_DEVICE ? KW_DMA_MEM_TO_DEV : KW_DMA_DEV_TO_MEM };
    struct kw_guard_trip t;
    uint32_t bus;
    int r;

    memset(&kw_guard_record, 0, sizeof kw_guard_record);
    CHECK(kw_dma_map(buf, sizeof buf, dir, &bus) == KW_OK);
    x.src = dir == KW_DMA_TO_DEVICE ? bus : reg;
    x.dst = dir == KW_DMA_TO_DEVICE ? reg : bus;
    dma_bench_step(0u);
    dma_bench_fault(DMA_FAULT_NONE, 0u);
    r = kw_dma_start(DMA, CHAN, &x);
    kw_guard_get(&t);
    if (good) {
        CHECK(r == KW_OK && t.trips == 0u);
    } else {
        CHECK(r == KW_EGUARD && t.trips == 1u && t.site == KW_GUARD_SITE_DMA && t.start == reg && t.count == 16u);
        CHECK(kw_guard_latched() && dma_bench_accesses() == 0u);        /* no register of the controller was touched
             * 컨트롤러 레지스터에 전혀 접근하지 않았다. */
    }
    if (r == KW_OK)
        CHECK(kw_dma_stop(DMA, CHAN, NULL) == KW_OK);
    kw_dma_unmap(buf, sizeof buf, dir, bus);
}

int main(void)
{
    static const struct { uint32_t base, size; } hosts[] = { { 0x5000, 0x1000 }, { 0x8000, 0x800 } };
    uint32_t i, width, k;

    dma_bench_reset(0u);
    kw_stub_reset();
    kw_stub_start();
    CHECK(kw_dma_request(DMA, CHAN, 0u, NULL, NULL) == KW_OK);
    for (i = 0; i < 2u; i++)
        for (k = 0; k < 2u; k++)
            for (width = 1; width <= 4u; width *= 2u) {
                const enum kw_dma_dir dir = k == 0u ? KW_DMA_TO_DEVICE : KW_DMA_FROM_DEVICE;

                start(hosts[i].base - 4u, width, dir, 1);
                start(hosts[i].base, width, dir, 0);
                start(hosts[i].base + 0x2Cu, width, dir, 0);            /* the command register of one of them
                     * 그중 하나의 명령 레지스터 */
                start(hosts[i].base + hosts[i].size - 4u, width, dir, 0);
                start(hosts[i].base + hosts[i].size, width, dir, 1);
            }
    CHECK(kw_dma_release(DMA, CHAN) == KW_OK && kw_sim_dma_live() == 0u && kw_sim_violations == 0u);
    printf("1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
