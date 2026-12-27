/* qemu_m3 전용 모델. 버스 주소와 CPU 주소가 같다. 두 바이트만 복사한다.
 * 실제 DMA나 IRQ가 없다. 완료 처리는 kw_dma_wait()의 폴링으로 호출된다. */
#include "learncopy.h"
#include <kw/dtcfg/learncopy.h>

static int probe(const struct kw_device *dev)
{
    int r = KW_DMA_LIFE(LEARNCOPY_ANY_CLOSED, dev, KW_DMA_LIFE_START);
    if (r != KW_OK)
        return r;
    struct kw_dma_ctlr *c = dev->data;
    c->nchan = 1;
    c->bursts = 1;
    c->burst_bytes = 1;
    return KW_OK;
}

static int start(const struct kw_device *dev, uint32_t chan,
                 const struct kw_dma_xfer *x, uint32_t wl)
{
    int r = KW_DMA_ISSUE(LEARNCOPY_ANY_CLOSED, dev, chan, x, wl,
                         LEARNCOPY_CLOSED_LO, LEARNCOPY_CLOSED_HI);
    (void)dev;
    if (r != KW_OK)
        return r;
    if (x->dir != KW_DMA_MEM_TO_MEM || x->width != 1 || x->len != 2 || x->flags)
        return KW_ENOTSUP;
    const uint8_t *src = (const uint8_t *)(uintptr_t)x->src;
    uint8_t *dst = (uint8_t *)(uintptr_t)x->dst;
    dst[0] = src[0];
    dst[1] = src[1];
    return KW_OK;
}

static int complete(const struct kw_device *dev)
{
    struct kw_dma_ctlr *c = dev->data;
    uint32_t key = kw_drv_spin_lock(&c->lock);
    int pending = c->ch[0].state == KW_DMA_CH_BUSY;
    if (pending)
        kw_dma_complete(c, 0, KW_OK);
    kw_drv_spin_unlock(&c->lock, key);
    return pending;
}

/* 복사는 start 안에서 끝난다. 남은 바이트는 항상 0이다. */
static int stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(LEARNCOPY_ANY_CLOSED, dev, chan, 1u) != KW_OK)
        return KW_EGUARD;
    (void)dev;
    *left = 0;
    return KW_OK;
}

static uint32_t left(const struct kw_device *dev, uint32_t chan)
{
    (void)KW_DMA_SLOT(LEARNCOPY_ANY_CLOSED, dev, chan, 1u);
    (void)dev;
    return 0;
}

const struct kw_dma_ops learncopy_api = { .start = start, .stop = stop, .left = left };
const struct kw_driver kw_drv_learncopy = {
    .probe = probe, .isr = complete, .api = &learncopy_api
};
