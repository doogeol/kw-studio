/* Arm CoreLink DMA-250, non-secure control frame (a build without TrustZone).
 *
 * One command of the hardware moves up to 65,535 units; a longer transfer is a row of commands that the interrupt handler
 * starts. Not used: command links and descriptors, software triggers, trigger outputs, GPO, pause, DISABLECMD, CLEARCMD,
 * the requests to all channels at once, peripheral flow control. */
#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/reg.h>
#include <kw/drv_os.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/dma.h>
#include <kw/dtcfg/dma250.h>
#include "dma250.h"

/* Unit registers: frame DMANSECCTRL at 0x0200, the only control frame of a build without TrustZone. */
#define DMA250_CHINTRSTATUS0    0x0200u /* RO  bit n: an enabled interrupt of channel n is pending */
#define DMA250_STATUS           0x0208u /* W1C bit 20 STAT_CTXERR; 19, 18: never write back (resume / cancel) */
#define DMA250_CTRL             0x020Cu /* RW  31:30 DISMINPWR, bit 0 INTREN_ANYCHINTR */
#define DMA250_CNTXBASE         0x0210u /* RW  context memory base; a write clears every channel */
#define DMA250_CHPTR            0x0214u /* RW  5:0 channel shown in CHCFG */
#define DMA250_CHCFG            0x0218u /* RW  bit 17 CHPRIV */
#define DMA250_STATUSPTR        0x02F0u /* RW  0: STATUSVAL shows the enabled channels */
#define DMA250_STATUSVAL        0x02F4u /* RO */
/* Frame DMAINFO at 0x0F00. */
#define DMA250_BUILDCFG0        0x0FB0u /* RO  18:16 log2 bus bytes, 9:4 channels - 1 */
#define DMA250_BUILDCFG1        0x0FB4u /* RO  8:0 trigger inputs, 0 = none */
#define DMA250_BUILDCFG2        0x0FB8u /* RO  bit 8 HAS_TZ */
#define DMA250_IIDR             0x0FC8u /* RO  31:20 product 0x250, 11:0 implementer 0x43B */
/* Channel frame n. The manual prints the frames of the channels 0 to 15; those above follow the same step. */
#define DMA250_CH(n)            (0x1000u + 0x100u * (n))
#define DMA250_CH_CMD           0x00u
#define DMA250_CH_STATUS        0x04u
#define DMA250_CH_INTREN        0x08u
#define DMA250_CH_CTRL          0x0Cu
#define DMA250_CH_SRCADDR       0x10u
#define DMA250_CH_DESADDR       0x18u
#define DMA250_CH_XSIZE         0x20u   /* 31:16 destination, 15:0 source units; always written equal */
#define DMA250_CH_SRCTRANSCFG   0x28u
#define DMA250_CH_DESTRANSCFG   0x2Cu
#define DMA250_CH_XADDRINC      0x30u   /* 31:16 destination, 15:0 source increment in units */
#define DMA250_CH_SRCTRIGINCFG  0x4Cu
#define DMA250_CH_DESTRIGINCFG  0x50u
#define DMA250_CH_AUTOCFG       0x74u
#define DMA250_CH_LINKADDR      0x78u
#define DMA250_CH_ERRINFO       0x90u

#define DMA250_IIDR_MASK        0xFFF00FFFu     /* variant and revision are not compared */
#define DMA250_IIDR_VALUE       0x2500043Bu
#define DMA250_HAS_TZ           KW_BIT(8)
#define DMA250_STAT_CTXERR      KW_BIT(20)
#define DMA250_CTRL_INIT        (0x80000000u | KW_BIT(0))   /* DISMINPWR = on (registers are never lost), ANYCHINTR */
#define DMA250_CHCFG_CHPRIV     KW_BIT(17)

#define DMA250_CMD_ENABLE       KW_BIT(0)       /* W1S; reads 1 while the command runs, waits or is paused */
#define DMA250_CMD_STOP         KW_BIT(3)       /* W1S; ignored when the channel is not enabled */
#define DMA250_STAT_DONE        KW_BIT(16)
#define DMA250_STAT_ERR         KW_BIT(17)
#define DMA250_STAT_ALL         0x000F0000u     /* DONE, ERR, DISABLED, STOPPED: W1C */
#define DMA250_INT_DONE_ERR     0x00000003u     /* CH_INTREN: done, error */

#define DMA250_CTRL_COPY        (1u << 9)       /* XTYPE = copy */
#define DMA250_CTRL_DONE_END    (1u << 21)      /* DONETYPE: at the end of the command */
#define DMA250_CTRL_DONE_CYCLE  (3u << 21)      /* DONETYPE: at every auto-restart cycle */
#define DMA250_CTRL_RELOAD_ALL  (7u << 18)      /* REGRELOADTYPE: both addresses and the sizes */
#define DMA250_CTRL_SRCTRIG     KW_BIT(25)      /* use the source trigger input */
#define DMA250_CTRL_DESTRIG     KW_BIT(26)      /* use the destination trigger input */
/* CH_*TRANSCFG. An address that advances: bursts up to 16, privileged, non-secure, Normal non-cacheable.
 * An address that stays (a peripheral register, or memory with a FIXED flag): one access per unit, privileged,
 * non-secure, Device. The manual does not say what a zero increment does with any other attribute. */
#define DMA250_TRANSCFG_MEM     0x000F0C44u
#define DMA250_TRANSCFG_DEV     0x00000C00u
#define DMA250_TRIG_HW_DMAC     0x00000A00u     /* hardware trigger, DMAC flow control, block of 1 unit */
#define DMA250_AUTO_FOREVER     KW_BIT(16)

#if KW_CFG_DMA_CYCLIC
#define DMA250_IS_RING(slot)    (((slot)->flags & KW_DMA_F_CYCLIC) != 0u)
#else
#define DMA250_IS_RING(slot)    0
#endif

/* Units of one command: below the 16-bit limit and a multiple of every block size up to 256. */
#define DMA250_CHUNK            65280u
/* Time-out of one poll: a stop has one, the handler at most two per channel. */
#define DMA250_POLL_US          (KW_CFG_DMA_TIMEOUT_US / 2u)

/* Aborts a channel and clears its flags. STOPCMD is ignored by an idle channel; "finished" is ENABLECMD = 0 and nothing
 * else, because STAT_STOPPED is not raised when the command had just ended.
 * With a context error pending the result is an error, too, because what the channel shows is not to be trusted. Its flags
 * stay: that error has stopped the other channels without an interrupt of theirs, and the one of the channel it has hit
 * must still bring the handler, which ends them all.
 * If the stop is not confirmed an error of the channel stays pending, for the next stop or the handler. DONE does not: the
 * handler would start the next command of a transfer that somebody has asked to stop.
 * KW_OK; KW_EIO: stopped, and an error was pending; KW_ETIMEOUT. */
static int dma250_halt(uintptr_t base, uint32_t chan)
{
    uintptr_t ch = base + DMA250_CH(chan);
    uint32_t s;
    int r;

    kw_reg_write32(ch + DMA250_CH_CMD, DMA250_CMD_STOP);
    r = kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US);
    s = kw_reg_read32(ch + DMA250_CH_STATUS);
    if ((kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR) != 0u)
        s = DMA250_STAT_ERR;
    else
        kw_reg_write32(ch + DMA250_CH_STATUS, r == KW_OK ? DMA250_STAT_ALL : DMA250_STAT_ALL & ~DMA250_STAT_ERR);
    return r == KW_OK && (s & DMA250_STAT_ERR) != 0u ? KW_EIO : r;
}

int dma250_hw_init(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t tz, b0, nch, en, n;
    int r = KW_DMA_LIFE(DMA250_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    r = KW_ENODEV;
    if ((kw_reg_read32(base + DMA250_IIDR) & DMA250_IIDR_MASK) != DMA250_IIDR_VALUE)
        goto fail;
    tz = kw_reg_read32(base + DMA250_BUILDCFG2) & DMA250_HAS_TZ;
    b0 = kw_reg_read32(base + DMA250_BUILDCFG0);
    nch = ((b0 >> 4) & 0x3Fu) + 1u;
    if (nch > 32u)
        goto fail;                              /* first: a register block that reads all ones is no TrustZone build */
    r = KW_ENOTSUP;
    if (tz != 0u)
        goto fail;                              /* a TrustZone build needs a secure-side set-up first */
    d->bus_log2 = (uint8_t)((b0 >> 16) & 7u);
    d->has_trig = (uint8_t)((kw_reg_read32(base + DMA250_BUILDCFG1) & 0x1FFu) != 0u);

    /* A context error of an earlier image would stop every channel that is started here, without a report. */
    kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    /* Stop what an earlier image, or the boot pin of the IP, left running: the context memory must not be initialised
     * under an active channel. An enabled channel has a valid context by definition. */
    kw_reg_write32(base + DMA250_STATUSPTR, 0u);
    en = kw_reg_read32(base + DMA250_STATUSVAL);
    r = KW_EIO;
    for (n = 0u; n < nch; n++)
        if ((en & KW_BIT(n)) != 0u && dma250_halt(base, n) == KW_ETIMEOUT)
            goto fail;
    if (cfg->ctx_base != 0u) {
        r = KW_EINVAL;
        if (cfg->ctx_size < 64u * nch)
            goto fail;                          /* 64 bytes of context per channel of the hardware */
        kw_reg_write32(base + DMA250_CNTXBASE, (uint32_t)cfg->ctx_base);
    }
    /* The flags of all channels of the hardware: an earlier image may have used more of them than this one has slots, and the
     * handler would never clear an interrupt that such a channel holds on the common line. */
    for (n = 0u; n < nch; n++)
        kw_reg_write32(base + DMA250_CH(n) + DMA250_CH_STATUS, DMA250_STAT_ALL);
    if (nch > KW_CFG_DMA_CHANNELS)
        nch = KW_CFG_DMA_CHANNELS;
    for (n = 0u; n < nch; n++) {
        kw_reg_write32(base + DMA250_CHPTR, n);
        kw_reg_write32(base + DMA250_CHCFG, DMA250_CHCFG_CHPRIV);  /* frame and transfers privileged */
    }
    kw_reg_write32(base + DMA250_CTRL, DMA250_CTRL_INIT);
    /* One unit per request; blocks of 1, 2, 4 .. 128 units only when the node vouches for BLKSIZE. */
    d->ctlr.bursts = (uint8_t)((cfg->flags & DMA250_F_TRIG_BLOCKS) != 0u ? 0xFFu : 0x01u);
    d->ctlr.burst_bytes = 0xFFFFu;
    d->ctlr.nchan = (uint8_t)nch;
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
fail:
    (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

/* Starts the next command of a transfer: units = what is left of it, in units. */
static void dma250_command(const struct kw_device *dev, uint32_t chan, uint32_t units, uint32_t wl)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);
    uint32_t n = units < DMA250_CHUNK ? units : DMA250_CHUNK;

    d->left[chan] = (units - n) << wl;
    kw_reg_write32(ch + DMA250_CH_XSIZE, n * 0x00010001u);
    kw_reg_write32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE);
}

/* The last look before the next command of a transfer goes on from the addresses that the controller holds, for a length that lies in
 * RAM. units: as for dma250_command(). KW_OK or KW_EGUARD. */
static int dma250_again(const struct kw_device *dev, uint32_t chan, uint32_t units, uint32_t wl)
{
#if DMA250_ANY_CLOSED
    const struct dma250_cfg *cfg = dev->cfg;
    const uintptr_t ch = cfg->res.base + DMA250_CH(chan);
    const uint32_t inc = kw_reg_read32(ch + DMA250_CH_XADDRINC), ctrl = kw_reg_read32(ch + DMA250_CH_CTRL);
    struct kw_dma_xfer y = { .src = kw_reg_read32(ch + DMA250_CH_SRCADDR), .dst = kw_reg_read32(ch + DMA250_CH_DESADDR),
                             .len = (units < DMA250_CHUNK ? units : DMA250_CHUNK) << wl };

    y.dir = (ctrl & DMA250_CTRL_SRCTRIG) != 0u ? KW_DMA_DEV_TO_MEM : (ctrl & DMA250_CTRL_DESTRIG) != 0u ? KW_DMA_MEM_TO_DEV : KW_DMA_MEM_TO_MEM;
    y.flags = (uint8_t)(((inc & 0xFFFFu) == 0u ? KW_DMA_F_SRC_FIXED : 0u) | (inc >> 16 == 0u ? KW_DMA_F_DST_FIXED : 0u));
    return KW_DMA_REISSUE(DMA250_ANY_CLOSED, dev, chan, &y, wl, DMA250_CLOSED_LO, DMA250_CLOSED_HI);
#else
    (void)dev; (void)chan; (void)units; (void)wl;
    return KW_OK;
#endif
}

static int dma250_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const int issue = KW_DMA_ISSUE(DMA250_ANY_CLOSED, dev, chan, x, wl, DMA250_CLOSED_LO, DMA250_CLOSED_HI);
    const struct dma250_cfg *cfg = dev->cfg;
    const struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch = base + DMA250_CH(chan);
    uint32_t prio = d->ctlr.ch[chan].req;
    uint32_t sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    uint32_t dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    uint32_t ctrl = wl | (prio << 4) | DMA250_CTRL_COPY | DMA250_CTRL_DONE_END;
    uint32_t trig = DMA250_TRIG_HW_DMAC;
    uint32_t autocfg = 0u, b;

    if (issue != KW_OK)
        return issue;
    if (wl > d->bus_log2 || prio > 15u)
        return KW_EINVAL;
    if (x->dir != KW_DMA_MEM_TO_MEM && d->has_trig == 0u)
        return KW_ENOTSUP;
#if KW_CFG_DMA_CYCLIC
    if ((x->flags & KW_DMA_F_CYCLIC) != 0u) {
        if ((x->len >> wl) > DMA250_CHUNK)
            return KW_EINVAL;                   /* a ring is one command */
        ctrl = wl | (prio << 4) | DMA250_CTRL_COPY | DMA250_CTRL_DONE_CYCLE | DMA250_CTRL_RELOAD_ALL;
        autocfg = DMA250_AUTO_FOREVER;
    }
#endif
    if ((kw_reg_read32(ch + DMA250_CH_CMD) & DMA250_CMD_ENABLE) != 0u)
        return KW_EBUSY;
    /* A context error that the handler has not seen yet would stop this transfer at once, without a report. While others
     * run the handler must end them first; else nobody is waiting for it. */
    if ((kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR) != 0u) {
        if (kw_dma_busy(&d->ctlr))
            return KW_EIO;
        kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    }
    if ((cfg->flags & DMA250_F_TRIG_BLOCKS) != 0u) {
        for (b = 1u; b * 2u <= x->burst; b *= 2u)
            ;
        trig |= (b - 1u) << 16;                 /* BLKSIZE = units - 1: how the manual is read here, not confirmed */
    }

    /* Every register the command depends on: nothing is trusted to hold a reset value. */
    if (x->dir == KW_DMA_DEV_TO_MEM) {
        ctrl |= DMA250_CTRL_SRCTRIG;
        kw_reg_write32(ch + DMA250_CH_SRCTRIGINCFG, trig);
    } else if (x->dir == KW_DMA_MEM_TO_DEV) {
        ctrl |= DMA250_CTRL_DESTRIG;
        kw_reg_write32(ch + DMA250_CH_DESTRIGINCFG, trig);
    }
    kw_reg_write32(ch + DMA250_CH_CTRL, ctrl);
    kw_reg_write32(ch + DMA250_CH_SRCADDR, x->src);
    kw_reg_write32(ch + DMA250_CH_DESADDR, x->dst);
    kw_reg_write32(ch + DMA250_CH_XADDRINC, (dinc << 16) | sinc);
    kw_reg_write32(ch + DMA250_CH_SRCTRANSCFG, sinc != 0u ? DMA250_TRANSCFG_MEM : DMA250_TRANSCFG_DEV);
    kw_reg_write32(ch + DMA250_CH_DESTRANSCFG, dinc != 0u ? DMA250_TRANSCFG_MEM : DMA250_TRANSCFG_DEV);
    kw_reg_write32(ch + DMA250_CH_AUTOCFG, autocfg);
    kw_reg_write32(ch + DMA250_CH_LINKADDR, 0u);
    kw_reg_write32(ch + DMA250_CH_INTREN, DMA250_INT_DONE_ERR);     /* locked while the channel is enabled */
    dma250_command(dev, chan, x->len >> wl, wl);
    return KW_OK;
}

/* Bytes left = units the command has not written + what follows the command. */
static uint32_t dma250_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(DMA250_ANY_CLOSED, dev, chan, KW_CFG_DMA_CHANNELS) != KW_OK)
        return 0u;

    const struct dma250_cfg *cfg = dev->cfg;
    const struct dma250_data *d = dev->data;
    uintptr_t ch = cfg->res.base + DMA250_CH(chan);

    return ((kw_reg_read32(ch + DMA250_CH_XSIZE) >> 16) << (kw_reg_read32(ch + DMA250_CH_CTRL) & 7u)) + d->left[chan];
}

static int dma250_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(DMA250_ANY_CLOSED, dev, chan, KW_CFG_DMA_CHANNELS) != KW_OK)
        return KW_EGUARD;

    const struct dma250_cfg *cfg = dev->cfg;
    int r = dma250_halt(cfg->res.base, chan);

    if (r == KW_OK)
        *left = dma250_left(dev, chan);
    return r;
}

/* Interrupt handler for every line: the channel lines or the combined line. Returns 1 only if it ended a transfer,
 * reported a round of a ring, or started the next command of a transfer. */
static int dma250_isr(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uintptr_t ch;
    uint32_t key, pend, ctx, s, c, wl;
    int n = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    pend = kw_reg_read32(base + DMA250_CHINTRSTATUS0);
    /* A context-memory error: while this flag is set the controller sends EVERY channel a stop request, also one that is
     * enabled later, and a channel that is stopped that way raises none of the interrupts enabled here. So clear the flag
     * first, then end every transfer that runs: none of them will report by itself, and their context is not to be
     * trusted. */
    ctx = kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR;
    if (ctx != 0u)
        kw_reg_write32(base + DMA250_STATUS, DMA250_STAT_CTXERR);
    for (c = 0u; c < d->ctlr.nchan; c++) {
        if ((pend & KW_BIT(c)) == 0u && ctx == 0u)
            continue;
        ch = base + DMA250_CH(c);
        s = kw_reg_read32(ch + DMA250_CH_STATUS) & DMA250_STAT_ALL;
#if KW_CFG_DRIVER_DEBUG
        if ((s & DMA250_STAT_ERR) != 0u)
            d->errinfo = kw_reg_read32(ch + DMA250_CH_ERRINFO);     /* cleared together with STAT_ERR */
#endif
        kw_reg_write32(ch + DMA250_CH_STATUS, s);           /* exactly what was read */
        if (d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
            continue;
        if (ctx != 0u || (s & DMA250_STAT_ERR) != 0u)
            d->ctlr.ch[c].result = KW_EIO;                  /* keep the fault if the stop times out */
        if (d->ctlr.ch[c].result == KW_OK) {
            if ((s & DMA250_STAT_DONE) == 0u)
                continue;
            /* DONE may be raised before the command has ended, and a channel that is enabled owns its buffers. Only a ring
             * goes on: the hardware has restarted it. */
            if (DMA250_IS_RING(&d->ctlr.ch[c]) ||
                kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US) == KW_OK) {
                if (d->left[c] == 0u) {
                    kw_dma_complete(&d->ctlr, c, KW_OK);
                    n = 1;
                    continue;
                }
                wl = kw_reg_read32(ch + DMA250_CH_CTRL) & 7u;
                if (dma250_again(dev, c, d->left[c] >> wl, wl) == KW_OK) {     /* the address registers point behind the last command */
                    dma250_command(dev, c, d->left[c] >> wl, wl);
                    n = 1;
                    continue;
                }
            }
        }
        /* A transfer that has failed, or a command that does not end. If the channel does not confirm the stop it goes on
         * owning its buffers and stays busy: the time-out of the consumer ends in kw_dma_stop(), which sees the same. */
        if (dma250_halt(base, c) != KW_ETIMEOUT) {
            kw_dma_complete(&d->ctlr, c, KW_EIO);
            n = 1;
        }
    }
    n = kw_dma_handled(&d->ctlr, n);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int dma250_suspend(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uint32_t key;
    int r = KW_DMA_LIFE(DMA250_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;
    if (r == KW_OK) {
        kw_reg_write32(cfg->res.base + DMA250_CTRL, 0u);    /* no interrupt; the unit may power down */
        d->ctlr.marks = 0u;
    }
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        (void)kw_clk_disable(&cfg->res.clk);
    return r;
}

static void dma250_remove(const struct kw_device *dev)
{
    const struct dma250_cfg *cfg = dev->cfg;
    struct dma250_data *d = dev->data;
    uint32_t key, on, c;

    if (KW_DMA_LIFE(DMA250_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    on = d->ctlr.marks & KW_DMA_M_ON;
    if (on != 0u) {
        kw_reg_write32(cfg->res.base + DMA250_STATUS, DMA250_STAT_CTXERR);      /* so that the flags of the channels go, too */
        for (c = 0u; c < d->ctlr.nchan; c++)
            (void)dma250_halt(cfg->res.base, c);
        kw_reg_write32(cfg->res.base + DMA250_CTRL, 0u);
    }
    d->ctlr.nchan = 0u;
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (on != 0u)
        (void)kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops dma250_api = {
    .start = dma250_start, .stop = dma250_stop, .left = dma250_left,
};

const struct kw_driver kw_drv_dma250 = {
    .isr = dma250_isr, .probe = dma250_hw_init, .remove = dma250_remove, .suspend = dma250_suspend, .resume = dma250_hw_init,
    .api = &dma250_api,
};
