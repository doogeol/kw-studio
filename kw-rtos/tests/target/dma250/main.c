/* A firmware whose first thread copies a block with every function of class dma: a consumer without a devicetree node.
 * 첫 스레드가 dma 클래스의 모든 함수로 블록을 복사하는 펌웨어다. 사용자의 devicetree 노드는 없다. */
#include <kw/kw.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include "devicetree_generated.h"

static uint32_t from[16] __attribute__((aligned(32))), to[16] __attribute__((aligned(32)));
static volatile int result;
static kw_thread_t thread;
static uint32_t stack[256];

static void done(void *arg, int status)
{
    (void)arg;
    result = status;
}

static int copy(const struct kw_device *dev)
{
    struct kw_dma_xfer x = { .len = sizeof to, .width = 4u, .burst = (uint8_t)kw_dma_burst(dev, 4u, 8u) };
    uint32_t left = 0u;
    int r;

    if (kw_dma_map(from, sizeof from, KW_DMA_TO_DEVICE, &x.src) != KW_OK)
        return KW_EINVAL;
    r = kw_dma_map(to, sizeof to, KW_DMA_FROM_DEVICE, &x.dst);
    if (r == KW_OK) {
        r = kw_dma_start(dev, 7u, &x);
        if (r == KW_OK)
            r = kw_dma_wait(dev, 7u, 1000u);
        if (kw_dma_status(dev, 7u, NULL) == KW_DMA_BUSY || kw_dma_stop(dev, 7u, &left) == KW_ETIMEOUT)
            return KW_ETIMEOUT;                 /* the buffers stay mapped / 버퍼 매핑을 유지한다 */
        kw_dma_unmap(to, sizeof to, KW_DMA_FROM_DEVICE, x.dst);
    }
    kw_dma_unmap(from, sizeof from, KW_DMA_TO_DEVICE, x.src);
    return r;
}

static void first(void *arg)
{
    const struct kw_device *dev = &kw_dev_test_dma250;

    (void)arg;
    if (kw_dma_request(dev, 7u, 15u, done, NULL) == KW_OK) {
        result = copy(dev);
        (void)kw_dma_release(dev, 7u);
    }
}

int main(void);
int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&thread, "first", first, NULL, stack, sizeof stack, 1, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}
