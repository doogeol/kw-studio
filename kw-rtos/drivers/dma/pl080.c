/* Arm PrimeCell DMA controllers PL080 (8 channels, 2 bus masters) and PL081 (2 channels, 1 bus master). A driver of class
 * "dma": kw/drivers/dma.h.
 *
 * A channel moves one block of at most 4,095 units by itself. A longer transfer is a chain of blocks: the first one stands in
 * the registers of the channel, the controller fetches the others from list items in the data of the device
 * (KW_CFG_PL080_LLI). The same items make a ring.
 *
 * Every access to a register is made with the lock of the controller held, on whatever core: erratum 756021 allows one bus
 * master at a time. Two more rules follow from the errata: no write of E = 1 to a channel that runs, so there is no pause
 * (756020), and pl080_glb(). They were published for the PL081; a PL080 with them is not known, nor one without. */
#include <stddef.h>
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/reg.h>
#include <kw/drv_os.h>
#include <kw/dma_map.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/dtcfg/pl080.h>
#include "pl080.h"

/* Global registers (one bit per channel in the status and clear registers). */
#define PL080_INT_STATUS        0x000u  /* RO  masked terminal count OR masked error */
#define PL080_INT_TC_STATUS     0x004u  /* RO  terminal count requests that pass Configuration.ITC */
#define PL080_INT_TC_CLEAR      0x008u  /* WO  write 1: clear the terminal count request */
#define PL080_INT_ERR_STATUS    0x00Cu  /* RO  error requests that pass Configuration.IE */
#define PL080_INT_ERR_CLEAR     0x010u  /* WO  write 1: clear the error request */
#define PL080_RAW_ERR_STATUS    0x018u  /* RO  error requests before the IE mask */
#define PL080_ENBLD_CHNS        0x01Cu  /* RO  1 = channel enabled */
#define PL080_CONFIG            0x030u  /* RW  bit 0 E: controller on; bits 1, 2: big-endian masters (left 0) */
#define PL080_SYNC              0x034u  /* RW  synchroniser per request line */
#define PL080_PERIPH_ID0        0xFE0u  /* RO  PeriphID0..3 at 0xFE0, 0xFE4, 0xFE8, 0xFEC, one byte each */

/* Channel registers. */
#define PL080_CH(n)             (0x100u + 0x20u * (n))
#define PL080_CH_SRC            0x00u
#define PL080_CH_DST            0x04u
#define PL080_CH_LLI            0x08u   /* 31:2 next list item, 0 = none; bit 0: master that fetches it */
#define PL080_CH_CONTROL        0x0Cu
#define PL080_CH_CONFIG         0x10u

#define PL080_CONFIG_E          KW_BIT(0)

#define PL080_CTL_I             KW_BIT(31)      /* the end of this block raises the terminal count request */
#define PL080_CTL_PRIV          KW_BIT(28)      /* HPROT: privileged; bufferable (29) and cacheable (30) stay 0 */
#define PL080_CTL_DI            KW_BIT(27)      /* destination address increments */
#define PL080_CTL_SI            KW_BIT(26)      /* source address increments */
#define PL080_CTL_D_M2          KW_BIT(25)      /* destination through AHB master 2 */
#define PL080_CTL_S_M2          KW_BIT(24)      /* source through AHB master 2 */
#define PL080_CTL_DWIDTH        KW_MASK(23, 21) /* 0 = 8, 1 = 16, 2 = 32 bit */
#define PL080_CTL_SWIDTH        KW_MASK(20, 18)
#define PL080_CTL_DBSIZE        KW_MASK(17, 15) /* burst: 0 = 1, 1 = 4, 2 = 8 ... 7 = 256 transfers */
#define PL080_CTL_SBSIZE        KW_MASK(14, 12)
#define PL080_CTL_SIZE          KW_MASK(11, 0)  /* write: transfers of this block; read: transfers left */

#define PL080_CC_ITC            KW_BIT(15)      /* pass the terminal count request on */
#define PL080_CC_IE             KW_BIT(14)      /* pass the error request on */
#define PL080_CC_FLOW           KW_MASK(13, 11) /* 0 mem-mem, 1 mem-periph, 2 periph-mem, DMAC counts: = kw_dma_xfer.dir */
#define PL080_CC_DST_PERIPH     KW_MASK(9, 6)   /* request line of the destination */
#define PL080_CC_SRC_PERIPH     KW_MASK(4, 1)   /* request line of the source */
#define PL080_CC_E              KW_BIT(0)       /* channel enable */

#define PL080_LLI_M2            KW_BIT(0)

#define PL080_ID_MASK           0x000FFFFFu     /* part number and designer; the revision is not compared */
#define PL080_ID_TWO_MASTERS    KW_BIT(27)      /* PeriphID3 bit 3 */
#define PL080_ID_CHANNELS(id)   (2u << (((id) >> 24) & 7u))     /* PeriphID3 bits 2:0 */

/* Reads a global register. Erratum 756021: a read in the bus cycle after a write to a channel register can have the bits of the
 * PREVIOUS content of that register in it, too. So it is read twice, and the second value counts. */
static uint32_t pl080_glb(uintptr_t base, uint32_t off)
{
    (void)kw_reg_read32(base + off);
    return kw_reg_read32(base + off);
}

/* Aborts a channel and drops its interrupt requests. Lock held. KW_OK: it is off. KW_EIO: it is off, and an error request was
 * pending. KW_ETIMEOUT: the controller does not confirm the stop, the channel may still use its buffers.
 * The write takes the mask bit IE away as well, so the error is read from the raw register. Erratum 756021 can only show the
 * channel as still on, which costs one more round of the poll; the raw register is read behind that poll. */
static int pl080_halt(uintptr_t base, uint32_t chan)
{
    int r;

    kw_reg_write32(base + PL080_CH(chan) + PL080_CH_CONFIG, 0u);
    r = kw_reg_poll32(base + PL080_ENBLD_CHNS, KW_BIT(chan), 0u, KW_CFG_DMA_TIMEOUT_US);
    if (r != KW_OK)
        return r;                               /* leave a pending raw error for the next stop */
    if ((kw_reg_read32(base + PL080_RAW_ERR_STATUS) & KW_BIT(chan)) != 0u)
        r = KW_EIO;
    kw_reg_write32(base + PL080_INT_TC_CLEAR, KW_BIT(chan));
    kw_reg_write32(base + PL080_INT_ERR_CLEAR, KW_BIT(chan));
    return r;
}

#if KW_CFG_PL080_LLI > 0
/* Takes the lowest free list item. Returns its number, or KW_CFG_PL080_LLI when there is none. */
static uint32_t pl080_lli_get(struct pl080_data *d)
{
    uint32_t i;

    for (i = 0u; i < KW_CFG_PL080_LLI; i++) {
        if ((d->lli_free & (1u << i)) != 0u) {
            d->lli_free = (uint16_t)(d->lli_free & ~(1u << i));
            break;
        }
    }
    return i;
}
#endif

/* Gives the items of the chain of a channel back: once per transfer. */
static void pl080_lli_put(struct pl080_data *d, uint32_t chan)
{
#if KW_CFG_PL080_LLI > 0
    d->lli_free |= d->lli_used[chan];
#else
    (void)d; (void)chan;
#endif
}

int pl080_hw_init(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t id, n, i;
    int r = KW_DMA_LIFE(PL080_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    id = kw_dma_id4(base + PL080_PERIPH_ID0);
    r = KW_ENODEV;
    if ((id & PL080_ID_MASK) != cfg->periph_id)
        goto fail;                              /* not the IP the node names */
    r = KW_EINVAL;
    if ((id & PL080_ID_TWO_MASTERS) == 0u && cfg->flags != 0u)
        goto fail;                              /* the node asks for master 2 of a one-master controller */
    n = PL080_ID_CHANNELS(id);
    r = KW_ENODEV;
    if (n > 8u)
        goto fail;
    kw_reg_write32(base + PL080_CONFIG, PL080_CONFIG_E);    /* controller on, both masters little-endian */
    r = KW_EIO;
    for (i = 0u; i < n; i++)                                /* whatever ran before this firmware may have left channels on */
        if (pl080_halt(base, i) == KW_ETIMEOUT)             /* KW_EIO: an old error request, which is cleared now */
            goto fail;
    kw_reg_write32(base + PL080_SYNC, cfg->sync);
#if KW_CFG_PL080_LLI > 0
    if (d->lli_bus == 0u) {                     /* once: the items stay mapped until pl080_remove() */
        r = kw_dma_map(d->lli, sizeof d->lli, KW_DMA_TO_DEVICE, &d->lli_bus);
        if (r != KW_OK)
            goto fail;
        d->lli_free = (uint16_t)((1u << KW_CFG_PL080_LLI) - 1u);
    }
#endif
    d->ctlr.bursts = 0xFDu;                     /* 1, 4, 8, 16, 32, 64, 128 units */
    d->ctlr.burst_bytes = 0xFFFFu;
    d->ctlr.nchan = (uint8_t)(n < PL080_SLOTS ? n : PL080_SLOTS);
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
fail:
    (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static int pl080_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const int issue = KW_DMA_ISSUE(PL080_ANY_CLOSED, dev, chan, x, wl, PL080_CLOSED_LO, PL080_CLOSED_HI);
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch = base + PL080_CH(chan);
    uint32_t req = d->ctlr.ch[chan].req;
    uint32_t units = x->len >> wl;
    uint32_t src = x->src, dst = x->dst;
    uint32_t first[4];                  /* the first block goes into the channel registers */
    uint32_t *head = first;             /* a ring: its first block is a list item as well */
    uint32_t *item = first;
    uint32_t ring = 0u;                 /* LLI word of the last block */
    uint32_t ctl, bcode, blk, n, sinc, dinc;
#if KW_CFG_PL080_LLI > 0
    uint32_t lm = (cfg->flags & PL080_F_LLI_M2) != 0u ? PL080_LLI_M2 : 0u;
    uint32_t used = 0u, i;
#endif

    if (issue != KW_OK)
        return issue;
    if (wl > 2u || (x->dir != KW_DMA_MEM_TO_MEM && req > 15u))
        return KW_EINVAL;
    if ((pl080_glb(base, PL080_ENBLD_CHNS) & KW_BIT(chan)) != 0u)
        return KW_EBUSY;

    /* Burst code: the largest of 1, 4, 8 .. 128 that is not above x->burst. That of a peripheral is one of them: the class has
     * checked it. */
    for (bcode = 0u; bcode < 7u && (4u << bcode) <= x->burst; bcode++)
        ;
    /* One block holds 4,095 units. A transfer that needs several is cut into whole bursts: the controller serves the tail of a
     * block from a peripheral by single requests only, and a peripheral may raise none. */
    blk = PL080_CTL_SIZE;
    if (units > blk && bcode != 0u)
        blk &= ~((2u << bcode) - 1u);

    sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    ctl = PL080_CTL_PRIV | KW_FIELD_PREP(PL080_CTL_DWIDTH, wl) | KW_FIELD_PREP(PL080_CTL_SWIDTH, wl) |
          KW_FIELD_PREP(PL080_CTL_DBSIZE, bcode) | KW_FIELD_PREP(PL080_CTL_SBSIZE, bcode);
    if (sinc != 0u)
        ctl |= PL080_CTL_SI;
    if (dinc != 0u)
        ctl |= PL080_CTL_DI;
    if ((cfg->flags & (x->dir == KW_DMA_DEV_TO_MEM ? PL080_F_PER_M2 : PL080_F_MEM_M2)) != 0u)
        ctl |= PL080_CTL_S_M2;
    if ((cfg->flags & (x->dir == KW_DMA_MEM_TO_DEV ? PL080_F_PER_M2 : PL080_F_MEM_M2)) != 0u)
        ctl |= PL080_CTL_D_M2;

#if KW_CFG_PL080_LLI > 0
    kw_dma_sync_for_cpu(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u) {
        i = pl080_lli_get(d);
        if (i >= KW_CFG_PL080_LLI)
            return KW_ENOMEM;
        used = 1u << i;
        ring = (d->lli_bus + 16u * i) | lm;
        head = item = &d->lli[4u * i];
    }
#endif
#elif KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u)
        return KW_ENOMEM;               /* a ring needs a list item */
#endif

    for (;;) {
        n = units < blk ? units : blk;
        units -= n;
        item[0] = src;
        item[1] = dst;
        item[3] = ctl | n;
        if (units == 0u)
            break;
#if KW_CFG_PL080_LLI > 0
        i = pl080_lli_get(d);
        if (i >= KW_CFG_PL080_LLI) {
            d->lli_free |= (uint16_t)used;
            return KW_ENOMEM;
        }
        used |= 1u << i;
        item[2] = (d->lli_bus + 16u * i) | lm;
        item = &d->lli[4u * i];
        if (sinc != 0u)
            src += n << wl;
        if (dinc != 0u)
            dst += n << wl;
#else
        return KW_ENOMEM;               /* more than one block and no list items */
#endif
    }
    item[2] = ring;                     /* 0: the chain ends here */
    item[3] |= PL080_CTL_I;             /* one terminal count per transfer (per round of a ring) */
#if KW_CFG_PL080_LLI > 0
    d->lli_used[chan] = (uint16_t)used;
    kw_dma_sync_for_device(d->lli_bus, sizeof d->lli, KW_DMA_TO_DEVICE);
#endif

    kw_reg_write32(base + PL080_INT_TC_CLEAR, KW_BIT(chan));
    kw_reg_write32(base + PL080_INT_ERR_CLEAR, KW_BIT(chan));
    kw_reg_write32(ch + PL080_CH_SRC, head[0]);
    kw_reg_write32(ch + PL080_CH_DST, head[1]);
    kw_reg_write32(ch + PL080_CH_LLI, head[2]);
    kw_reg_write32(ch + PL080_CH_CONTROL, head[3]);
    /* Both request fields get the line: the field of a memory side is ignored by the controller. */
    kw_reg_write32(ch + PL080_CH_CONFIG, PL080_CC_E | PL080_CC_ITC | PL080_CC_IE |
                   KW_FIELD_PREP(PL080_CC_FLOW, x->dir) |
                   KW_FIELD_PREP(PL080_CC_DST_PERIPH, req) | KW_FIELD_PREP(PL080_CC_SRC_PERIPH, req));
    return KW_OK;
}

/* Bytes that are not written yet: the count of the block in the registers and those of the blocks behind it. The controller
 * counts at the destination. */
static uint32_t pl080_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(PL080_ANY_CLOSED, dev, chan, PL080_SLOTS) != KW_OK)
        return 0u;

    const struct pl080_cfg *cfg = dev->cfg;
    uintptr_t ch = cfg->res.base + PL080_CH(chan);
    uint32_t lli, ctl, units;

    do {                                /* a block boundary between the two reads: read again */
        lli = kw_reg_read32(ch + PL080_CH_LLI);
        ctl = kw_reg_read32(ch + PL080_CH_CONTROL);
    } while (lli != kw_reg_read32(ch + PL080_CH_LLI));
    units = ctl & PL080_CTL_SIZE;
#if KW_CFG_PL080_LLI > 0
    {
        const struct pl080_data *d = dev->data;
        uint32_t end = 0u;              /* a chain ends at LLI = 0, a ring at its first item */
        uint32_t i, idx;

#if KW_CFG_DMA_CYCLIC
        if ((d->ctlr.ch[chan].flags & KW_DMA_F_CYCLIC) != 0u) {
            /* The first item of the ring: pl080_start() has taken it first, so it is the lowest one. */
            for (i = 0u; i < KW_CFG_PL080_LLI - 1u && (d->lli_used[chan] & (1u << i)) == 0u; i++)
                ;
            end = d->lli_bus + 16u * i;
        }
#endif
        for (i = 0u; i < KW_CFG_PL080_LLI && (lli & ~3u) != end; i++) {    /* bounded: a dead controller gives any value */
            idx = ((lli & ~3u) - d->lli_bus) / 16u;
            if (idx >= KW_CFG_PL080_LLI)
                break;
            units += d->lli[4u * idx + 3u] & PL080_CTL_SIZE;
            lli = d->lli[4u * idx + 2u];
        }
    }
#endif
    return units << KW_FIELD_GET(PL080_CTL_SWIDTH, ctl);
}

static int pl080_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(PL080_ANY_CLOSED, dev, chan, PL080_SLOTS) != KW_OK)
        return KW_EGUARD;

    const struct pl080_cfg *cfg = dev->cfg;
    int r = pl080_halt(cfg->res.base, chan);

    if (r != KW_ETIMEOUT) {
        *left = pl080_left(dev, chan);          /* the count reads 0 behind the last block */
        pl080_lli_put(dev->data, chan);
    }
    return r;
}

/* The handler of every line of the controller: the combined one, or terminal count and error. Returns 1 only if it has ended a
 * transfer or reported a round of a ring, so that a line that cannot be served gets masked. */
static int pl080_isr(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch;
    uint32_t key, tc, err, en, c;
    int r, s, n = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    if (pl080_glb(base, PL080_INT_STATUS) != 0u) {
        tc = kw_reg_read32(base + PL080_INT_TC_STATUS);     /* after a read: no erratum 756021 */
        err = kw_reg_read32(base + PL080_INT_ERR_STATUS);
        kw_reg_write32(base + PL080_INT_TC_CLEAR, tc);      /* exactly what was read */
        kw_reg_write32(base + PL080_INT_ERR_CLEAR, err);
        /* Read behind the clears: what the channels show now is not older than the requests that were dropped, and a request
         * that comes from now on raises the line again. */
        en = kw_reg_read32(base + PL080_ENBLD_CHNS);
        for (c = 0u; c < d->ctlr.nchan; c++) {
            if (((tc | err) & KW_BIT(c)) == 0u || d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
                continue;
            if ((err & KW_BIT(c)) != 0u)
                d->ctlr.ch[c].result = KW_EIO;  /* the cause was cleared, but halt may time out */
            r = d->ctlr.ch[c].result;
#if KW_CFG_DMA_CYCLIC
            if (r == KW_OK && (d->ctlr.ch[c].flags & KW_DMA_F_CYCLIC) != 0u) {
                kw_dma_complete(&d->ctlr, c, KW_OK);        /* one round or more; the ring stays busy and keeps its items */
                n = 1;
                continue;
            }
#endif
            if ((en & KW_BIT(c)) != 0u) {
                /* Still on. At the end of a block the controller raises the request first; then it loads the next item or
                 * switches the channel off, and nobody says how long that takes. Nothing linked and nothing left to move is
                 * the end of the last block. Anything else is a block in the middle, whose request a controller may raise,
                 * too: ignored. */
                ch = base + PL080_CH(c);
                if (r == KW_OK && (kw_reg_read32(ch + PL080_CH_LLI) != 0u ||
                                   (kw_reg_read32(ch + PL080_CH_CONTROL) & PL080_CTL_SIZE) != 0u))
                    continue;
                s = pl080_halt(base, c);                    /* it is about to go off by itself */
                if (s == KW_ETIMEOUT)
                    continue;                               /* it still owns its buffers: the stop of the consumer says so */
                if (s != KW_OK)
                    r = s;
            }
            pl080_lli_put(d, c);
            kw_dma_complete(&d->ctlr, c, r);
            n = 1;
        }
    }
    n = kw_dma_handled(&d->ctlr, n);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int pl080_suspend(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uint32_t key;
    int r = KW_DMA_LIFE(PL080_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;
    if (r == KW_OK) {
        kw_reg_write32(cfg->res.base + PL080_CONFIG, 0u);   /* controller off: no channel is enabled */
        d->ctlr.marks = 0u;
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static void pl080_remove(const struct kw_device *dev)
{
    const struct pl080_cfg *cfg = dev->cfg;
    struct pl080_data *d = dev->data;
    uint32_t key, on, i;

    if (KW_DMA_LIFE(PL080_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    on = d->ctlr.marks & KW_DMA_M_ON;
    if (on != 0u) {
        for (i = 0u; i < d->ctlr.nchan; i++)
            (void)pl080_halt(cfg->res.base, i);
        kw_reg_write32(cfg->res.base + PL080_CONFIG, 0u);
    }
    d->ctlr.nchan = 0u;
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
#if KW_CFG_PL080_LLI > 0
    if (d->lli_bus != 0u) {
        kw_dma_unmap(d->lli, sizeof d->lli, KW_DMA_TO_DEVICE, d->lli_bus);
        d->lli_bus = 0u;
    }
#endif
    if (on != 0u)
        (void)kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops pl080_api = {
    .start = pl080_start, .stop = pl080_stop, .left = pl080_left,
};

const struct kw_driver kw_drv_pl080 = {
    .isr = pl080_isr, .probe = pl080_hw_init, .remove = pl080_remove, .suspend = pl080_suspend, .resume = pl080_hw_init,
    .api = &pl080_api,
};
