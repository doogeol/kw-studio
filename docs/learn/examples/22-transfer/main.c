#include "../21-uart/lesson.h"
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/drivers/i2c.h>
#include "devicetree_generated.h"

static KW_DMA_BUF(sample, 2);
static KW_DMA_BUF(copy, 2);

/* 드라이버 쪽에서 하는 일. 길이가 2여도 매핑할 때는 패딩까지 포함한다. */
static int copy_sample(const struct kw_device *dma)
{
    struct kw_dma_xfer x = { .dir = KW_DMA_MEM_TO_MEM, .len = 2, .width = 1 };
    int r = kw_dma_request(dma, 0, 0, NULL, NULL);
    if (r != KW_OK)
        return r;
    r = kw_dma_map(sample, sizeof sample, KW_DMA_TO_DEVICE, &x.src);
    if (r != KW_OK)
        goto release;
    r = kw_dma_map(copy, sizeof copy, KW_DMA_FROM_DEVICE, &x.dst);
    if (r != KW_OK)
        goto unmap_source;

    r = kw_dma_start(dma, 0, &x);
    if (r == KW_OK) {
        r = kw_dma_wait(dma, 0, 1000);
        if (r != KW_OK && kw_dma_status(dma, 0, NULL) == KW_DMA_BUSY) {
            /* 멈추지 않았다. 두 버퍼 모두 그대로 보존한 채 실습을 끝낸다. */
            (void)kw_dma_release(dma, 0);
            return r;
        }
    }
    kw_dma_unmap(copy, sizeof copy, KW_DMA_FROM_DEVICE, x.dst);
unmap_source:
    kw_dma_unmap(sample, sizeof sample, KW_DMA_TO_DEVICE, x.src);
release:
    {
        int end = kw_dma_release(dma, 0);
        return r == KW_OK ? end : r;
    }
}

int run_lesson(void)
{
    const uint8_t reg = 0;
    int r = kw_dev_get(&kw_dev_i2c0);
    if (r != KW_OK)
        return r;
    r = kw_i2c_write_read(&kw_dev_i2c0, 0x48, &reg, 1, sample, 2);
    kw_dev_put(&kw_dev_i2c0);
    if (r != KW_OK)
        return r;
    (void)kw_printf("I2C 0x48 → %02x %02x\n", (unsigned)sample[0], (unsigned)sample[1]);
    r = copy_sample(&kw_dev_dma0);
    if (r != KW_OK)
        return r;
    if (sample[0] != copy[0] || sample[1] != copy[1])
        return KW_EIO;
    (void)kw_printf("DMA 복사 후 값 = %u\n", 256u * copy[0] + copy[1]);
    return KW_OK;
}
