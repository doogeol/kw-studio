/* The core of class "dma": what every driver of a DMA controller shares. It checks the arguments, owns the lock of the
 * controller and the state of the channels, and makes one jump into the driver, with the lock held. The interface is
 * kw/drivers/dma.h.
 *
 * What the code below relies on and what it guarantees:
 * - A slot, and every word of the data of a driver, changes only under kw_dma_ctlr.lock. The lock masks interrupts, so on
 *   the interrupt core a handler never meets its own lock.
 * - KW_DMA_CH_BUSY means that the hardware was started and neither the handler nor a stop has finished with it. A slot gets
 *   busy before the lock is released, so the handler finds a channel that completes at once busy; start() of a driver runs
 *   for an idle slot only, so a running channel is never programmed again.
 * - Every transfer that was started is ended by one of two things: its callback, once, or the stop that returns. stop() of a
 *   driver clears the causes of the channel before the lock is released, so there is no callback after a stop.
 * - A channel whose stop the hardware did not confirm is never forgotten: it stays busy, or, once its owner has released it,
 *   lost. Either way it holds a reference, so its controller is neither suspended nor removed. The handlers serve busy slots
 *   only, so nobody hears of a lost one.
 * - Lock order: the controller, then any lock of a consumer. The core takes no lock of a consumer and never sleeps. */
#include <stddef.h>
#include <kw/class.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/guard.h>
#include <kw/kw_export.h>
#include <kw/reg.h>
#include "devicetree_generated.h"
#include "dma/dma_owner.h"

/* A call on a device that waits for its driver indexes kw_api_none[]. */
_Static_assert(sizeof(struct kw_dma_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

#if KW_DT_DMA_SLOTS > KW_CFG_DMA_CHANNELS
#error "KW_CFG_DMA_CHANNELS: a dmas property of the devicetree names a channel at or above it: raise the option or use a lower channel"
#endif

/* The operation of the driver behind a controller: one jump, for this file only. */
#define DMA_OP(dev, op)     (KW_API(dev, struct kw_dma_ops)->op)

#if KW_CFG_DMA_CYCLIC
#define DMA_FLAGS_OK        (KW_DMA_F_SRC_FIXED | KW_DMA_F_DST_FIXED | KW_DMA_F_CYCLIC)
#else
#define DMA_FLAGS_OK        (KW_DMA_F_SRC_FIXED | KW_DMA_F_DST_FIXED)
#endif

/* The slot of a channel that the caller owns, or NULL: out of range, free, or lost. Lock held. */
static struct kw_dma_chan *dma_chan(const struct kw_device *dev, uint32_t chan)
{
    struct kw_dma_ctlr *c = dev->data;

    if (chan >= c->nchan || (uint32_t)c->ch[chan].state - KW_DMA_CH_IDLE > KW_DMA_CH_BUSY - KW_DMA_CH_IDLE)
        return NULL;
    return &c->ch[chan];
}

#if KW_DT_DMA_GRANTS > 0
/* 1 if the data of a flash go through the channel now and the caller does not hold the bus. Such a transfer has to end by itself or
 * by the driver that waits for it: behind a stop of somebody else the channel is idle with nothing left, as behind a good end, and
 * the driver would report a page as written that the chip has got a part of. Lock held. */
static int dma_is_foreign(const struct kw_device *dev, uint32_t chan, const struct kw_dma_chan *ch)
{
    const struct kw_dma_grant *g;

    if (ch->state != KW_DMA_CH_BUSY || (ch->flags & KW_DMA_F_OWNER) == 0u)
        return 0;
    for (g = kw_dma_grants; g != kw_dma_grants + KW_DT_DMA_GRANTS; g++)
        if (g->dma == dev && g->chan == chan && kw_spi_is_mine(g->owner))
            return 0;
    return 1;
}
#else
#define dma_is_foreign(dev, chan, ch)   0
#endif

/* Ends the transfer of a claimed or lost channel, which is idle then; *left: bytes that were not written. Lock held. The
 * results of kw_dma_stop(). */
static int dma_end(const struct kw_device *dev, uint32_t chan, struct kw_dma_chan *ch, uint32_t *left)
{
    struct kw_dma_ctlr *c = dev->data;
    int r;

    if (ch->state < KW_DMA_CH_BUSY)
        return ch->result;                      /* how the last transfer ended; nothing is left */
    r = DMA_OP(dev, stop)(dev, chan, left);
    if (r != KW_ETIMEOUT) {                     /* stopped: KW_OK, or KW_EIO for an error that was pending */
        if (ch->result == KW_EIO)               /* a previous abort saw the fault but timed out */
            r = KW_EIO;
        c->marks |= KW_DMA_M_LATE;              /* its interrupt may be on its way to a handler that finds nothing */
        ch->result = (int8_t)r;
        ch->state = KW_DMA_CH_IDLE;             /* a completion that was pending is gone: no callback */
    }
    return r;
}

/* Ends the transfer and frees the slot in one lock section, so that no start of another thread comes between them. Lock
 * held. KW_OK: the caller gives the reference of the channel back when it has released the lock. */
static int dma_free(const struct kw_device *dev, uint32_t chan, struct kw_dma_chan *ch)
{
    uint32_t left;

    if (dma_end(dev, chan, ch, &left) == KW_ETIMEOUT)
        return KW_ETIMEOUT;                     /* the hardware still runs: the slot does not get free */
    ch->state = KW_DMA_CH_FREE;
    return KW_OK;                               /* also after KW_EIO: that was the last transfer */
}

int kw_dma_request(const struct kw_device *dev, uint32_t chan, uint32_t req,
                   void (*done)(void *arg, int status), void *arg)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key;
    int r, lost = 0;

    r = kw_dev_get(dev);                        /* KW_ENODEV unless ready; the controller keeps its driver */
    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&c->lock);
    if (chan >= c->nchan || req > 255u) {
        r = KW_EINVAL;
    } else {
        ch = &c->ch[chan];
        lost = ch->state == KW_DMA_CH_LOST;
        if (lost)
            (void)dma_free(dev, chan, ch);      /* has it stopped at last? The reference of its old owner is still held */
        if (ch->state != KW_DMA_CH_FREE) {
            r = KW_EBUSY;
        } else {
            ch->done = done;
            ch->arg = arg;
            ch->req = (uint8_t)req;
            ch->result = KW_OK;
            ch->state = KW_DMA_CH_IDLE;
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (r != KW_OK || lost)
        kw_dev_put(dev);                        /* one reference per claimed channel, never two */
    return r;
}

int kw_dma_release(const struct kw_device *dev, uint32_t chan)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    r = ch == NULL ? KW_EINVAL : dma_is_foreign(dev, chan, ch) ? KW_EPERM : dma_free(dev, chan, ch);
    if (r == KW_ETIMEOUT)
        ch->state = KW_DMA_CH_LOST;             /* the handlers serve busy slots only: no callback from here on */
    kw_drv_spin_unlock(&c->lock, key);
    if (r == KW_OK)
        kw_dev_put(dev);
    return r;
}

uint32_t kw_dma_burst(const struct kw_device *dev, uint32_t width, uint32_t want)
{
    const struct kw_dma_ctlr *c = dev->data;
    uint32_t b = 128u;

    while (b > 1u && (b > want || (c->bursts & b) == 0u || b * width > c->burst_bytes))
        b >>= 1;
    return b;
}

/* The last look at the addresses of a transfer before the controller gets them, behind that of kw_dma_map(): a bus master
 * with a wrong address destroys whatever lies there. 1: good. 0: *at and *len are what no bus master may touch. */
static int dma_memory(const struct kw_dma_xfer *x, uint32_t *at, uint32_t *len)
{
    if (x->dir != KW_DMA_DEV_TO_MEM) {
        *at = x->src;
        *len = (x->flags & KW_DMA_F_SRC_FIXED) != 0u ? x->width : x->len;
        if (!kw_dma_ram_ok(*at, *len, KW_DMA_TO_DEVICE))
            return 0;
    }
    if (x->dir != KW_DMA_MEM_TO_DEV) {
        *at = x->dst;
        *len = (x->flags & KW_DMA_F_DST_FIXED) != 0u ? x->width : x->len;
        if (!kw_dma_ram_ok(*at, *len, KW_DMA_FROM_DEVICE))
            return 0;
    }
    return 1;
}

/* ---- register blocks that are closed to DMA --------------------------------------------------------- */
#if KW_DT_DMA_CLOSED > 0
_Static_assert(KW_DMA_PASS_OWNER >> 8 == KW_DMA_F_OWNER && (DMA_FLAGS_OK & KW_DMA_F_OWNER) == 0u, "dma_run() makes one of the other");
#define DMA_CLOSED  1u                          /* `how` of dma_run() */

/* The register of a peripheral transfer: it does not advance. */
static inline uint32_t dma_reg(const struct kw_dma_xfer *x) { return x->dir == KW_DMA_MEM_TO_DEV ? x->dst : x->src; }

/* The entry check, with the constants in the code: does the device side that the caller names lie in a closed block? */
static inline int dma_is_closed(const struct kw_dma_xfer *x)
{
    const uint32_t reg = dma_reg(x);

    return x->dir != KW_DMA_MEM_TO_MEM && kw_dt_dma_closed(reg, reg + x->width - 1u);
}

#if KW_DT_DMA_GRANTS > 0
/* The row of the generated table that lets this transfer use a data register inside a closed block, or NULL. */
static const struct kw_dma_grant *dma_grant(const struct kw_device *dev, uint32_t chan, uint32_t dir, uint32_t reg)
{
    const struct kw_dma_grant *g;

    for (g = kw_dma_grants; g != kw_dma_grants + KW_DT_DMA_GRANTS; g++)
        if (g->reg == reg && g->chan == chan && g->dma == dev && dir <= KW_DMA_DEV_TO_MEM && (g->dirs >> dir & 1u) != 0u)
            return g;
    return NULL;
}
#endif

/* 1 if [at, at + len) is a range and no byte of it is closed: the table, not the constants of the entry check. The rows are sorted and
 * apart from each other, so the first one behind `at` decides. */
static int dma_is_open(uint32_t at, uint32_t len)
{
    const struct kw_dma_closed *b;

    if (len == 0u || len - 1u > UINT32_MAX - at)
        return 0;
    for (b = kw_dma_closed; b != kw_dma_closed + KW_DT_DMA_CLOSED; b++) {
        if (at < b->base)
            return len <= b->base - at;
        if (at - b->base < b->size)
            return 0;
    }
    return 1;
}

/* The cold half of KW_DMA_ISSUE() and KW_DMA_REISSUE(): a side is near a closed block, or the pass is not the one of a plain start.
 * It judges what the driver is about to write into the hardware and relies on nothing that kw_dma_start() has found out. */
int kw_dma_issue_cold(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t how)
{
    struct kw_dma_ctlr *c = dev->data;
    const uint32_t wl = how & 0xFFu, open = kw_dma_pass_open(x, chan);
    uint32_t side, owner;

    if ((how & KW_DMA_AGAIN) == 0u) {
        const uint32_t pass = c->pass;

        owner = pass == (open | KW_DMA_PASS_OWNER);
        if (!KW_GUARD_CHECK(DMA_PASS, owner != 0u || pass == open))
            return kw_guard_trip(KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)dev, chan);
    } else {
        owner = c->ch[chan].flags & KW_DMA_F_OWNER;
    }
    for (side = 0u; side < 2u; side++) {
        const uint32_t at = side == 0u ? x->src : x->dst;
        const int device = x->dir == (side == 0u ? KW_DMA_DEV_TO_MEM : KW_DMA_MEM_TO_DEV);
        const int stays = device || (x->flags & (side == 0u ? KW_DMA_F_SRC_FIXED : KW_DMA_F_DST_FIXED)) != 0u;
        const uint32_t len = !stays ? x->len : wl <= 3u ? 1u << wl : 0u;
        int good;

#if KW_DT_DMA_GRANTS > 0
        if (owner != 0u && device) {                /* the data register, of 32 bits, and nothing else */
            const struct kw_dma_grant *g = len <= 4u ? dma_grant(dev, chan, x->dir, at) : NULL;

            /* The pass is a word in RAM: who starts holds the bus as well. A handler that goes on with a transfer holds nothing. */
            good = g != NULL && ((how & KW_DMA_AGAIN) != 0u || kw_spi_is_mine(g->owner));
        } else
#endif
            good = dma_is_open(at, len);
        if (!KW_GUARD_CHECK(DMA_ISSUE, good))
            return kw_guard_trip(KW_GUARD_SITE_DMA, at, len);
    }
    (void)owner;
    if ((how & KW_DMA_AGAIN) == 0u)
        c->pass = 0u;
    return KW_OK;
}

/* KW_DMA_SLOT() of a driver whose stop() or left() has been called past this file: dma_chan() knows no such channel. */
int kw_dma_no_slot(const struct kw_device *dev, uint32_t chan)
{
    return kw_guard_trip(KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)dev, chan);
}

/* The state has one writer, the driver core; that of a copy of the device may say anything, so it has to be one of the image. The core
 * also calls remove() behind a probe() whose interrupt line was refused, in the state of a start. */
int kw_dma_life(const struct kw_device *dev, uint32_t what)
{
    const uint32_t state = kw_dev_state(dev);
    uint32_t i;

    for (i = 0u; i < KW_DT_NUM_DEVICES && kw_devices[i] != dev; i++)
        ;
    if (KW_GUARD_CHECK(DMA_LIFE, i < KW_DT_NUM_DEVICES && (state == KW_DEV_STARTING || (what == KW_DMA_LIFE_STOP && state == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_DMA_PASS, (uint32_t)(uintptr_t)dev, what);
}
#else
#define DMA_CLOSED          0u                  /* nothing is */
#define dma_is_closed(x)    0
#endif

/* ---- start ------------------------------------------------------------------------------------------- */
#if KW_DT_DMA_GRANTS > 0
#define DMA_RUN_INLINE __attribute__((noinline))        /* two callers */
#else
#define DMA_RUN_INLINE inline __attribute__((always_inline))
#endif
/* how: 0, DMA_CLOSED: the device side is closed to DMA, or KW_DMA_PASS_OWNER: it is, and the caller has come through the door. */
static DMA_RUN_INLINE int dma_run(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t how)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, wl = 0u, at = 0u, len = 0u;
    int r, good;

    while ((1u << wl) != x->width) {            /* 1, 2, 4, 8 -> 0..3 */
        if (++wl > 3u)
            return KW_EINVAL;
    }
    if (x->dir > KW_DMA_DEV_TO_MEM || x->len == 0u || ((x->src | x->dst | x->len) & (x->width - 1u)) != 0u)
        return KW_EINVAL;
    /* Only advancing memory addresses have to cover the whole transfer on the 32-bit bus. The comparison, which is almost
     * never true, comes first: this function has a limit of cycles (tests/emu/test_dma_pl330_m0.py). */
    if ((x->len - 1u > UINT32_MAX - x->src && x->dir != KW_DMA_DEV_TO_MEM && !(x->flags & KW_DMA_F_SRC_FIXED)) ||
        (x->len - 1u > UINT32_MAX - x->dst && x->dir != KW_DMA_MEM_TO_DEV && !(x->flags & KW_DMA_F_DST_FIXED)))
        return KW_EINVAL;
    if ((x->flags & ~DMA_FLAGS_OK) != 0u)
        return KW_ENOTSUP;
    /* A peripheral and its controller must mean the same burst: never round. */
    if (x->dir != KW_DMA_MEM_TO_MEM && kw_dma_burst(dev, x->width, x->burst) != (x->burst != 0u ? x->burst : 1u))
        return KW_EINVAL;
    good = dma_memory(x, &at, &len);            /* not under the lock: it masks interrupts */

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (!kw_dev_is_ready(dev)) {
        r = KW_ENODEV;                          /* suspended: suspend() of the driver looks under the same lock */
    } else if (ch->state != KW_DMA_CH_IDLE) {
        r = KW_EBUSY;
    } else if (!KW_GUARD_CHECK(DMA_M3, good)) {
        r = kw_guard_trip(KW_GUARD_SITE_DMA, at, len);
#if KW_DT_DMA_CLOSED > 0
    } else if (!KW_GUARD_CHECK(DMA_ENTRY, how != DMA_CLOSED)) {
        r = kw_guard_trip(KW_GUARD_SITE_DMA, dma_reg(x), x->len);
#endif
    } else {
#if KW_DT_DMA_CLOSED > 0
        c->pass = (uint16_t)(kw_dma_pass_open(x, chan) | (how & KW_DMA_PASS_OWNER));
#endif
        r = DMA_OP(dev, start)(dev, chan, x, wl);
#if KW_DT_DMA_CLOSED > 0
        c->pass = 0u;                           /* also behind a driver that has not used it */
#endif
        if (r == KW_OK) {
            ch->result = KW_OK;                 /* faults stay latched for this transfer only */
            ch->flags = (uint8_t)(x->flags | (how & KW_DMA_PASS_OWNER) >> 8);      /* KW_DMA_F_OWNER */
            ch->state = KW_DMA_CH_BUSY;         /* before the lock is released: the handler needs the lock */
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    return r;
}

int kw_dma_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
#if KW_DT_DMA_CLOSED > 0
    /* The driver reads the addresses again behind every check, also behind its own. They are ours from here on: a handler or another
     * core that changes *x meanwhile changes nothing. */
    const struct kw_dma_xfer own = *x;

    x = &own;
#endif
    return dma_run(dev, chan, x, dma_is_closed(x) ? DMA_CLOSED : 0u);
}

#if KW_DT_DMA_GRANTS > 0
/* For drivers/spi/spi_dma.c: no export line, see dma_owner.h. */
int kw_dma_start_owner(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x)
{
    const struct kw_dma_grant *g;

    if (!dma_is_closed(x))
        return kw_dma_start(dev, chan, x);
    g = x->width <= 4u ? dma_grant(dev, chan, x->dir, dma_reg(x)) : NULL;
    if (g != NULL && !kw_spi_is_mine(g->owner))
        return KW_EPERM;
    if (!KW_GUARD_CHECK(DMA_OWNER, g != NULL))
        return kw_guard_trip(KW_GUARD_SITE_DMA, dma_reg(x), x->len);
    return dma_run(dev, chan, x, KW_DMA_PASS_OWNER);
}
#endif

int kw_dma_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, n = 0u;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    r = ch == NULL ? KW_EINVAL : dma_is_foreign(dev, chan, ch) ? KW_EPERM : dma_end(dev, chan, ch, &n);
    kw_drv_spin_unlock(&c->lock, key);
    if (r == KW_OK && left != NULL)
        *left = n;
    return r;
}

int kw_dma_status(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    struct kw_dma_ctlr *c = dev->data;
    struct kw_dma_chan *ch;
    uint32_t key, n = 0u;
    int r;

    key = kw_drv_spin_lock(&c->lock);
    ch = dma_chan(dev, chan);
    if (ch == NULL) {
        r = KW_EINVAL;
    } else if (ch->state == KW_DMA_CH_BUSY) {
        r = KW_DMA_BUSY;
        n = DMA_OP(dev, left)(dev, chan);
    } else {
        r = ch->result;
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (left != NULL)
        *left = n;
    return r;
}

int kw_dma_poll(const struct kw_device *dev)
{
    struct kw_dma_ctlr *c = dev->data;
    uint32_t key, late;
    int r;

    if (!kw_dev_is_ready(dev))
        return 0;                               /* suspended or failed: its clock may be off. The handler looks again, locked */
    /* The mark is for the interrupt handler: taken away for this run, so that the result says what this run has done, and set
     * behind one that did the work of an interrupt which may still come. */
    key = kw_drv_spin_lock(&c->lock);
    late = c->marks & KW_DMA_M_LATE;
    c->marks = (uint8_t)(c->marks & ~KW_DMA_M_LATE);
    kw_drv_spin_unlock(&c->lock, key);
    r = dev->drv->isr(dev);
    if (r != 0 || late != 0u) {
        key = kw_drv_spin_lock(&c->lock);
        c->marks |= KW_DMA_M_LATE;
        kw_drv_spin_unlock(&c->lock, key);
    }
    return r;
}

int kw_dma_wait(const struct kw_device *dev, uint32_t chan, uint32_t timeout_us)
{
    uint32_t left = 0u;
    int r;

    for (;;) {
        (void)kw_dma_poll(dev);
        r = kw_dma_status(dev, chan, NULL);
        if (r != KW_DMA_BUSY)
            return r;
        if (timeout_us == 0u)
            break;
        timeout_us--;
        kw_drv_udelay(1u);
    }
    r = kw_dma_stop(dev, chan, &left);          /* left 0: it has completed after all */
    return r == KW_OK && left != 0u ? KW_ETIMEOUT : r;
}

/* ---- for the drivers -------------------------------------------------------------------------------- */
void kw_dma_complete(struct kw_dma_ctlr *c, uint32_t chan, int status)
{
    struct kw_dma_chan *ch = &c->ch[chan];

    ch->result = (int8_t)status;
#if KW_CFG_DMA_CYCLIC
    if (status != KW_OK || (ch->flags & KW_DMA_F_CYCLIC) == 0u)
#endif
        ch->state = KW_DMA_CH_IDLE;
    if (ch->done != NULL)
        ch->done(ch->arg, status);
}

int kw_dma_busy(const struct kw_dma_ctlr *c)
{
    uint32_t i;

    for (i = 0u; i < c->nchan; i++)
        if (c->ch[i].state >= KW_DMA_CH_BUSY)
            return 1;
    return 0;
}

uint32_t kw_dma_id4(uintptr_t addr)
{
    uint32_t id = 0u, i;

    for (i = 0u; i < 4u; i++)
        id |= (kw_reg_read32(addr + 4u * i) & 0xFFu) << (8u * i);
    return id;
}

#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers the structures that a driver of this class compiles in. */
int kw_dma_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
#endif

/* ---- a module that goes ----------------------------------------------------------------------------- */
#if KW_CFG_MODULES
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t i, chan, n = 0u;

    for (i = 0u; i < KW_DT_NUM_DEVICES; i++) {
        const struct kw_device *dev = kw_devices[i];
        struct kw_dma_ctlr *c = dev->data;

        if (kw_dev_class[i] != KW_CLASS_DMA || dev->drv == NULL)
            continue;                           /* a controller that waits for its driver may have no data at all */
        for (chan = 0u; chan < c->nchan; chan++) {
            struct kw_dma_chan *ch = &c->ch[chan];
            uint32_t key = kw_drv_spin_lock(&c->lock);
            /* Look and release in one lock section: the thread of the module may still give the channel back itself, and
             * another consumer may claim it. */
            int mine = ch->state != KW_DMA_CH_FREE &&
                       ((uintptr_t)ch->done - lo < hi - lo || (uintptr_t)ch->arg - lo < hi - lo);
            int r = mine ? dma_free(dev, chan, ch) : KW_EINVAL;

            kw_drv_spin_unlock(&c->lock, key);
            if (r == KW_OK)
                kw_dev_put(dev);
            n += (uint32_t)mine;                /* KW_ETIMEOUT counts, too: the loader asks again */
        }
    }
    return n;
}
#endif

/* ---- exports for loadable modules ------------------------------------------------------------------- */
KW_EXPORT_HEADER(dma, "kw/drivers/dma.h");
KW_EXPORT_RULE(dma, "const " KW_EXPORT_CODES
               " KW_DMA_MEM_TO_MEM KW_DMA_MEM_TO_DEV KW_DMA_DEV_TO_MEM KW_DMA_F_SRC_FIXED KW_DMA_F_DST_FIXED "
               "KW_DMA_F_CYCLIC KW_DMA_F_DEV_FC KW_DMA_BUSY");
KW_EXPORT(dma, kw_dma_request);
KW_EXPORT(dma, kw_dma_release);
KW_EXPORT(dma, kw_dma_burst);
KW_EXPORT(dma, kw_dma_start);
KW_EXPORT(dma, kw_dma_stop);
KW_EXPORT(dma, kw_dma_status);
KW_EXPORT(dma, kw_dma_poll);
KW_EXPORT(dma, kw_dma_wait);
#if KW_CFG_DRIVER_MODULES
KW_EXPORT_HEADER(dma_drv, "kw/drivers/dma.h");
KW_EXPORT_RULE(dma_drv, "const " KW_EXPORT_CODES
               " KW_DMA_MEM_TO_MEM KW_DMA_MEM_TO_DEV KW_DMA_DEV_TO_MEM KW_DMA_F_SRC_FIXED KW_DMA_F_DST_FIXED "
               "KW_DMA_F_CYCLIC KW_DMA_F_DEV_FC KW_DMA_BUSY KW_DMA_CH_FREE KW_DMA_CH_IDLE KW_DMA_CH_BUSY "
               "KW_DMA_CH_LOST KW_DMA_M_ON KW_DMA_M_LATE");
KW_EXPORT_ATTR(dma_drv, kw_dma_driver_register, kw_dma_driver_register, "uses=kw_driver,kw_dma_ops,kw_dma_ctlr");
KW_EXPORT(dma_drv, kw_dma_complete);
KW_EXPORT(dma_drv, kw_dma_busy);
KW_EXPORT(dma_drv, kw_dma_id4);
#endif
