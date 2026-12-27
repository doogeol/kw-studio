/* See simdma.h.
 * simdma.h 참고 */
#include <kw/reg.h>
#include <kw/dtcfg/simdma.h>
#include "simdma.h"
#include "simdma_model.h"               /* the registers / 레지스터 */

static uintptr_t base_of(const struct kw_device *dev)
{
    return ((const struct simdma_cfg *)dev->cfg)->res.base;
}

/* The channel is off when this returns KW_OK. Lock held.
 * KW_OK를 반환하면 채널이 꺼져 있다. 락을 잡은 상태다. */
static int simdma_halt(uintptr_t base, uint32_t chan)
{
    kw_reg_write32(base + SIMDMA_CH(chan) + SIMDMA_CH_CMD, SIMDMA_CMD_ABORT);
    if ((kw_reg_read32(base + SIMDMA_ACTIVE) & KW_BIT(chan)) == 0u)
        return KW_OK;
    return kw_reg_poll32(base + SIMDMA_ACTIVE, KW_BIT(chan), 0u, KW_CFG_DMA_TIMEOUT_US);
}

int simdma_hw_init(const struct kw_device *dev)
{
    struct simdma_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t caps, n, i;
    int r = KW_DMA_LIFE(SIMDMA_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    if (kw_dma_id4(base + SIMDMA_ID) != SIMDMA_ID_VALUE)
        return KW_ENODEV;
    caps = kw_reg_read32(base + SIMDMA_CAPS);
    n = caps & SIMDMA_CAPS_CHANNELS;
    for (i = 0; i < n; i++)
        if ((kw_reg_read32(base + SIMDMA_ACTIVE) & KW_BIT(i)) != 0u && simdma_halt(base, i) != KW_OK)
            return KW_EIO;
    kw_reg_write32(base + SIMDMA_DONE, 0xFFFFFFFFu);
    kw_reg_write32(base + SIMDMA_ERR, 0xFFFFFFFFu);
    kw_reg_write32(base + SIMDMA_CONF, SIMDMA_CONF_ON);
    d->ctlr.nchan = (uint8_t)(n < KW_CFG_DMA_CHANNELS ? n : KW_CFG_DMA_CHANNELS);
    d->ctlr.bursts = (uint8_t)(caps >> 8);
    d->ctlr.burst_bytes = (uint16_t)(caps >> 16);
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
}

static int simdma_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const int issue = KW_DMA_ISSUE(SIMDMA_ANY_CLOSED, dev, chan, x, wl, SIMDMA_CLOSED_LO, SIMDMA_CLOSED_HI);
    struct simdma_data *d = dev->data;
    uintptr_t base = base_of(dev), ch = base + SIMDMA_CH(chan);
    uint32_t ctrl = x->dir | wl << 2, burst = x->burst != 0u ? x->burst : 1u;

    if (issue != KW_OK)
        return issue;
    if ((x->width == 8u && (kw_reg_read32(base + SIMDMA_CAPS) & SIMDMA_CAPS_BUS64) == 0u) ||
        (x->dir != KW_DMA_MEM_TO_MEM && d->ctlr.ch[chan].req > KW_FIELD_MAX(SIMDMA_CTRL_REQ)))
        return KW_EINVAL;
    if (x->dir == KW_DMA_MEM_TO_MEM)
        burst = kw_dma_burst(dev, x->width, burst);
    if (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u)
        ctrl |= SIMDMA_CTRL_SRC_INC;
    if (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u)
        ctrl |= SIMDMA_CTRL_DST_INC;
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u)
        ctrl |= SIMDMA_CTRL_RING;
#endif
    if ((kw_reg_read32(base + SIMDMA_ACTIVE) & KW_BIT(chan)) != 0u)
        return KW_EBUSY;
    kw_reg_write32(ch + SIMDMA_CH_SRC, x->src);
    kw_reg_write32(ch + SIMDMA_CH_DST, x->dst);
    kw_reg_write32(ch + SIMDMA_CH_LEFT, x->len >> wl);
    kw_reg_write32(ch + SIMDMA_CH_CTRL, ctrl | KW_FIELD_PREP(SIMDMA_CTRL_BURST, burst) |
                                        KW_FIELD_PREP(SIMDMA_CTRL_REQ, d->ctlr.ch[chan].req));
    kw_reg_write32(ch + SIMDMA_CH_CMD, SIMDMA_CMD_START);
    return KW_OK;
}

static uint32_t simdma_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(SIMDMA_ANY_CLOSED, dev, chan, KW_CFG_DMA_CHANNELS) != KW_OK)
        return 0u;

    uintptr_t ch = base_of(dev) + SIMDMA_CH(chan);

    return kw_reg_read32(ch + SIMDMA_CH_LEFT) << KW_FIELD_GET(SIMDMA_CTRL_WIDTH, kw_reg_read32(ch + SIMDMA_CH_CTRL));
}

static int simdma_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(SIMDMA_ANY_CLOSED, dev, chan, KW_CFG_DMA_CHANNELS) != KW_OK)
        return KW_EGUARD;

    uintptr_t base = base_of(dev);
    int r;

    if (simdma_halt(base, chan) != KW_OK)
        return KW_ETIMEOUT;
    *left = simdma_left(dev, chan);
    r = (kw_reg_read32(base + SIMDMA_ERR) & KW_BIT(chan)) != 0u ? KW_EIO : KW_OK;     /* before it is cleared / 지우기 전 */
    kw_reg_write32(base + SIMDMA_DONE, KW_BIT(chan));
    kw_reg_write32(base + SIMDMA_ERR, KW_BIT(chan));
    return r;
}

static int simdma_isr(const struct kw_device *dev)
{
    struct simdma_data *d = dev->data;
    uintptr_t base = base_of(dev);
    uint32_t key = kw_drv_spin_lock(&d->ctlr.lock);
    uint32_t done, err, active, i;
    int work = 0;

    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock
                                                             * 호출자가 확인한 뒤 절전 상태에 들어가 클록이 없다. */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    done = kw_reg_read32(base + SIMDMA_DONE);
    err = kw_reg_read32(base + SIMDMA_ERR);
    if ((done | err) != 0u) {
        kw_reg_write32(base + SIMDMA_DONE, done);
        kw_reg_write32(base + SIMDMA_ERR, err);
    }
    active = kw_reg_read32(base + SIMDMA_ACTIVE);
    for (i = 0; i < d->ctlr.nchan; i++) {
        if (((done | err) & KW_BIT(i)) == 0u || d->ctlr.ch[i].state != KW_DMA_CH_BUSY)
            continue;
        /* Only a ring goes on: a channel that still runs has not ended, whatever the status says, and owns its buffers.
         * 링만 계속 동작한다. 아직 동작 중인 채널은 상태가 무엇을 나타내든 끝나지 않았으며 버퍼를 계속 소유한다. */
        if ((active & KW_BIT(i)) != 0u && (d->ctlr.ch[i].flags & KW_DMA_F_CYCLIC) == 0u)
            continue;
        kw_dma_complete(&d->ctlr, i, (err & KW_BIT(i)) != 0u ? KW_EIO : KW_OK);
        work = 1;
    }
    work = kw_dma_handled(&d->ctlr, work);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return work;
}

static int simdma_suspend(const struct kw_device *dev)
{
    struct simdma_data *d = dev->data;
    uint32_t key;
    int busy, r = KW_DMA_LIFE(SIMDMA_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    busy = kw_dma_busy(&d->ctlr);
    if (!busy) {
        kw_reg_write32(base_of(dev) + SIMDMA_CONF, 0u);
        d->ctlr.marks = 0u;
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return busy ? KW_EBUSY : KW_OK;
}

static void simdma_remove(const struct kw_device *dev)
{
    struct simdma_data *d = dev->data;
    uint32_t key;

    if (KW_DMA_LIFE(SIMDMA_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    kw_reg_write32(base_of(dev) + SIMDMA_CONF, 0u);
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
}

const struct kw_dma_ops simdma_api = { .start = simdma_start, .stop = simdma_stop, .left = simdma_left };

const struct kw_driver kw_drv_simdma = {
    .isr = simdma_isr, .probe = simdma_hw_init, .remove = simdma_remove, .suspend = simdma_suspend, .resume = simdma_hw_init,
    .api = &simdma_api,
};
_Static_assert(sizeof(struct simdma_data) <= KW_DT_DATA_WORDS_SIMDMA * sizeof(uintptr_t),
               "simdma: raise data-words in bindings/dma/simdma.json");
