/* Driver for the Arm CoreLink DMA-330 (PL330), revision r1p0 and later. The controller has no register for an address or a
 * length: each channel is a thread that runs a small program from memory, and this driver writes one program per transfer.
 *
 * What the code below relies on:
 * - A program is rewritten only while its thread is Stopped and no DMAGO is pending: pl330_start() makes sure of both. A DMAGO
 *   that is pending keeps its channel busy, so neither suspend() nor remove() runs while one exists.
 * - Event n belongs to channel n, and its INTEN bit is set from the probe to the removal. So INTMIS shows a transfer that has
 *   ended whether or not the interrupt line is on, and INTCLR, which ignores an event without that bit, always works.
 * - Every program ends with DMAWMB, DMASEV n, DMAEND: a pending event says that all data are written. Nothing else does: SARn
 *   and DARn follow the instructions, their writes wait in a queue, and a kill drops what is still in there.
 * - A program for a peripheral has a DMAWMB behind every store. So a thread that waits for a request has written everything
 *   that it has loaded, and a receive that is stopped because no more data come knows exactly what has arrived.
 * - The threads have the security state of the manager. A transfer over an event or a request interface that the chip has made
 *   secure ends with a fault, KW_EIO, if the manager is non-secure. */
#include <stddef.h>
#include <kw/drivers/clock.h>
#include <kw/dtcfg/pl330.h>
#include <kw/reg.h>
#include "pl330.h"

#define PL330_INTEN         0x020u  /* RW  bit n = 1: event n drives irq[n] */
#define PL330_INTMIS        0x028u  /* RO  irq[n] active */
#define PL330_INTCLR        0x02Cu  /* WO  write 1: clear irq[n]; works only while INTEN[n] = 1 */
#define PL330_FSRD          0x030u  /* RO  bit 0: the manager thread is Faulting */
#define PL330_FSRC          0x034u  /* RO  bit n: channel thread n is Faulting (completing) */
#define PL330_FTR(n)        (0x040u + 4u * (n))     /* RO  fault type of channel n */
#define PL330_CSR(n)        (0x100u + 8u * (n))     /* RO  3:0 state of channel thread n */
#define PL330_CPC(n)        (0x104u + 8u * (n))     /* RO  its program counter */
#define PL330_SAR(n)        (0x400u + 0x20u * (n))  /* RO  next source address */
#define PL330_DAR(n)        (0x404u + 0x20u * (n))  /* RO  next destination address */
#define PL330_DBGSTATUS     0xD00u  /* RO  bit 0: the debug instruction has not been taken yet */
#define PL330_DBGCMD        0xD04u  /* WO  0: execute DBGINST0 / DBGINST1. Never read */
#define PL330_DBGINST0      0xD08u  /* WO  31:24 byte 1, 23:16 byte 0, 10:8 channel, bit 0: 1 = channel thread */
#define PL330_DBGINST1      0xD0Cu  /* WO  bytes 5..2 */
#define PL330_CR0           0xE00u  /* RO  21:17 events - 1, 16:12 interfaces - 1, 6:4 channels - 1, 2 manager non-secure,
                                     *     0 interfaces exist */
#define PL330_CRD           0xE14u  /* RO  29:20 MFIFO lines - 1, 11:8 writes in the queue - 1, 2:0 log2 of the
                                     *     bus bytes */
#define PL330_PERIPH_ID0    0xFE0u  /* RO  the first of four ID bytes, one per word */

#define PL330_ID_MASK       0x000FFFFFu
#define PL330_ID_VALUE      0x00041330u     /* 23:20, the revision: 0 = r0p0, 1 = r1p0, 2 = r1p1, 3 = r1p2 */

#define PL330_CSR_STATE     0xFu
#define PL330_ST_STOPPED    0x0u
#define PL330_ST_WAIT_PERIPH 0x7u   /* in DMAWFP: nothing is loaded that is not written */
#define PL330_ST_KILLING    0x8u
#define PL330_ST_COMPLETING 0x9u
#define PL330_ST_FAULTING   0xEu    /* Faulting completing; 0xF is Faulting */

/* CCR, written by DMAMOV only. Cache bits and the endian swap stay 0. */
#define PL330_CCR_SRC_PRIV  KW_BIT(8)
#define PL330_CCR_SRC_NS    KW_BIT(9)
#define PL330_CCR_DST_PRIV  KW_BIT(22)
#define PL330_CCR_DST_NS    KW_BIT(23)

/* DBGINST0 of the instructions that go through the debug registers. */
#define PL330_DBG_KILL_MANAGER  0x00010000u                             /* DMAKILL, manager thread */
#define PL330_DBG_KILL(n)       (0x00010001u | ((uint32_t)(n) << 8))    /* DMAKILL, channel thread n */
#define PL330_DBG_GO(n, ns)     (((uint32_t)(n) << 24) | ((0xA0u | ((uint32_t)(ns) << 1)) << 16))  /* DMAGO n, <DBGINST1> */

/* Registers of DMAMOV. */
#define PL330_MOV_SAR       0u
#define PL330_MOV_CCR       1u
#define PL330_MOV_DAR       2u

/* Where things are in every program (see pl330_build()). */
#define PL330_PROG_SAR_IMM  8u      /* operand of DMAMOV SAR */
#define PL330_PROG_DAR_IMM  14u     /* operand of DMAMOV DAR */
#define PL330_PROG_CCR_IMM  20u     /* operand of DMAMOV CCR */
#define PL330_PROG_BODY     24u     /* first byte behind the four moves */

/* Time a thread gets to execute its DMAEND after the event, before it is killed instead. */
#define PL330_END_US        8u
/* Time-out of one poll. A start has at most eight polls and PL330_END_US, a stop four, so that no call waits longer than
 * KW_CFG_DMA_TIMEOUT_US in total. */
#define PL330_POLL_US       (KW_CFG_DMA_TIMEOUT_US / 10u)

/* ---- program generator ------------------------------------------------------------------------------ */
/* Each function writes at p and returns the first free byte behind it. */

/* Byte by byte: operands lie at any address, and a Cortex-M0 faults on an unaligned word. */
static uint8_t *pl330_mov(uint8_t *p, uint32_t rd, uint32_t imm)
{
    p[0] = 0xBCu;                       /* DMAMOV rd, imm32: operand little-endian, any alignment */
    p[1] = (uint8_t)rd;
    p[2] = (uint8_t)imm;
    p[3] = (uint8_t)(imm >> 8);
    p[4] = (uint8_t)(imm >> 16);
    p[5] = (uint8_t)(imm >> 24);
    return p + 6;
}

static uint8_t *pl330_put(uint8_t *p, const uint8_t *body, uint32_t blen)
{
    while (blen-- != 0u)
        *p++ = *body++;
    return p;
}

/* count (0 .. 65,791) runs of body: full nests of 256 runs each, then one loop for the rest. */
static uint8_t *pl330_loop(uint8_t *p, uint32_t count, const uint8_t *body, uint32_t blen)
{
    uint32_t nests = count >> 8;
    uint32_t rest = count & 0xFFu;

    if (nests != 0u) {
        *p++ = 0x20u;                   /* DMALP lc0, nests */
        *p++ = (uint8_t)(nests - 1u);
        *p++ = 0x22u;                   /* DMALP lc1, 256 */
        *p++ = 0xFFu;
        p = pl330_put(p, body, blen);
        *p++ = 0x3Cu;                   /* DMALPEND lc1: back to the first byte of the body */
        *p++ = (uint8_t)blen;
        *p++ = 0x38u;                   /* DMALPEND lc0: back to DMALP lc1 */
        *p++ = (uint8_t)(blen + 4u);
    }
    if (rest != 0u) {
        *p++ = 0x20u;                   /* DMALP lc0, rest */
        *p++ = (uint8_t)(rest - 1u);
        p = pl330_put(p, body, blen);
        *p++ = 0x38u;                   /* DMALPEND lc0 */
        *p++ = (uint8_t)blen;
    }
    return p;
}

/* Body of a peripheral loop, PL330_DEV_BODY bytes. cb = 0: single forms (one unit per request), 2: burst forms. */
#define PL330_DEV_BODY      6u
static void pl330_dev_body(uint8_t *b, uint32_t dir, uint32_t p3, uint32_t cb)
{
    b[0] = (uint8_t)(0x30u | cb);       /* DMAWFP p, single / burst */
    b[1] = (uint8_t)p3;
    if (dir == KW_DMA_DEV_TO_MEM) {
        b[2] = (uint8_t)(0x25u | cb);   /* DMALDPS / DMALDPB p: load and acknowledge */
        b[3] = (uint8_t)p3;
        b[4] = (uint8_t)(0x09u | cb);   /* DMASTS / DMASTB */
    } else {
        b[2] = (uint8_t)(0x05u | cb);   /* DMALDS / DMALDB */
        b[3] = (uint8_t)(0x29u | cb);   /* DMASTPS / DMASTPB p: store and acknowledge */
        b[4] = (uint8_t)p3;
    }
    b[5] = 0x13u;                       /* DMAWMB: the write is complete before the thread waits for the next request */
}

static uint32_t pl330_ccr(const struct pl330_data *d, uint32_t beats, uint32_t wl, uint32_t sinc, uint32_t dinc)
{
    uint32_t ccr = PL330_CCR_SRC_PRIV | PL330_CCR_DST_PRIV |
                   ((beats - 1u) << 4) | (wl << 1) | sinc |             /* source: length, size, increment */
                   ((beats - 1u) << 18) | (wl << 15) | (dinc << 14);    /* destination */

    if (d->ns != 0u)
        ccr |= PL330_CCR_SRC_NS | PL330_CCR_DST_NS;     /* a non-secure channel must not ask for secure accesses */
    return ccr;
}

/* Writes the program of one transfer into the buffer of the channel. KW_OK or KW_ENOMEM (too many bursts). */
static int pl330_build(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint8_t *p = d->prog[chan];
    uint8_t body[PL330_DEV_BODY];
    uint32_t p3 = (uint32_t)d->ctlr.ch[chan].req << 3;
    uint32_t sinc = (x->dir != KW_DMA_DEV_TO_MEM && (x->flags & KW_DMA_F_SRC_FIXED) == 0u) ? 1u : 0u;
    uint32_t dinc = (x->dir != KW_DMA_MEM_TO_DEV && (x->flags & KW_DMA_F_DST_FIXED) == 0u) ? 1u : 0u;
    uint32_t beats = 16u, bs = 4u;      /* units per burst and its log2 */
    uint32_t units = x->len >> wl;
    uint32_t tail, cb;

    /* The burst: a power of two that fits the MFIFO share. For a peripheral it is the caller's value, which the class has
     * checked against the same share. Units for a fixed address are not packed: each takes a line (see pl330_hw_init()). */
    while (beats > 1u && ((beats << wl) > d->ctlr.burst_bytes || (dinc == 0u && (d->ctlr.bursts & beats) == 0u) ||
                          (x->dir != KW_DMA_MEM_TO_MEM && beats > x->burst))) {
        beats >>= 1;
        bs--;
    }
    tail = units & (beats - 1u);        /* units after the last whole burst */
    units >>= bs;                       /* whole bursts */
    if (units > 65791u)
        return KW_ENOMEM;

    p = pl330_mov(p, PL330_MOV_DAR, 0u);            /* erratum 619517 (r1p0); harmless on later revisions */
    p = pl330_mov(p, PL330_MOV_SAR, x->src);        /* operand at PL330_PROG_SAR_IMM */
    p = pl330_mov(p, PL330_MOV_DAR, x->dst);        /* operand at PL330_PROG_DAR_IMM */
    p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, beats, wl, sinc, dinc));
    if (x->dir == KW_DMA_MEM_TO_MEM) {
        body[0] = 0x04u;                            /* DMALD */
        body[1] = 0x08u;                            /* DMAST */
        p = pl330_loop(p, units, body, 2u);
        if (tail != 0u) {                           /* one shorter burst */
            p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, tail, wl, sinc, dinc));
            p = pl330_put(p, body, 2u);
        }
    } else {
        /* Burst or single forms: by what the peripheral raises, never by what fits the MFIFO. A burst request satisfies
         * DMAWFP single without being consumed, so single forms would then run without waiting. */
        cb = (x->burst > 1u || (cfg->flags & PL330_F_PERIPH_BURST) != 0u) ? 2u : 0u;
        if ((cfg->flags & PL330_F_NO_FLUSHP) == 0u) {
            *p++ = 0x35u;                           /* DMAFLUSHP p: the peripheral sends its request level again */
            *p++ = (uint8_t)p3;
        }
        pl330_dev_body(body, x->dir, p3, cb);
        p = pl330_loop(p, units, body, PL330_DEV_BODY);
        if (tail != 0u) {
            if ((cfg->flags & PL330_F_PERIPH_BURST) != 0u) {
                /* The peripheral raises burst requests only: one request moves the rest. */
                p = pl330_mov(p, PL330_MOV_CCR, pl330_ccr(d, tail, wl, sinc, dinc));
                p = pl330_put(p, body, PL330_DEV_BODY - 1u);    /* the DMAWMB of every program follows */
            } else {
                pl330_dev_body(body, x->dir, p3, 0u);   /* single requests: always one unit, whatever CCR says */
                p = pl330_loop(p, tail, body, PL330_DEV_BODY);
            }
        }
    }
    *p++ = 0x13u;                       /* DMAWMB: every write of this channel has finished */
    *p++ = 0x34u;                       /* DMASEV chan: event n belongs to channel n */
    *p++ = (uint8_t)(chan << 3);
    *p = 0x00u;                         /* DMAEND */
    return KW_OK;
}

/* ---- debug instructions, kill, go ------------------------------------------------------------------- */
/* The lock of the controller is held in all of them: DBGINST0, DBGINST1 and DBGCMD belong together. */

/* Waits until the debug interface has taken the last instruction. KW_OK or KW_ETIMEOUT. */
static int pl330_debug_idle(uintptr_t base)
{
    if ((kw_reg_read32(base + PL330_DBGSTATUS) & 1u) == 0u)     /* nearly always: then without the call */
        return KW_OK;
    return kw_reg_poll32(base + PL330_DBGSTATUS, 1u, 0u, PL330_POLL_US);
}

/* Executes one instruction through the debug registers. KW_OK; KW_ETIMEOUT: the interface was busy and nothing was written;
 * KW_EBUSY: written, but not taken in time, so it may still be executed. */
static int pl330_exec(uintptr_t base, uint32_t inst0, uint32_t inst1)
{
    /* A write while the previous instruction is pending would be ignored. */
    if (pl330_debug_idle(base) != KW_OK)
        return KW_ETIMEOUT;
    kw_reg_write32(base + PL330_DBGINST0, inst0);
    kw_reg_write32(base + PL330_DBGINST1, inst1);
    kw_reg_write32(base + PL330_DBGCMD, 0u);
    return pl330_debug_idle(base) == KW_OK ? KW_OK : KW_EBUSY;
}

/* Brings a channel thread to Stopped from any state and drops its event. ev: NULL, or where to store whether the event was
 * pending, that is, whether the program had executed its DMASEV. KW_OK, or KW_ETIMEOUT: the thread may still run, a kill may be
 * under way, and an event that is pending stays so for the next call or the handler. */
static int pl330_kill(const struct kw_device *dev, uint32_t chan, uint32_t *ev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t st = kw_reg_read32(base + PL330_CSR(chan)) & PL330_CSR_STATE;
    uint32_t e;

    if (st != PL330_ST_STOPPED) {
        /* A stop (ev is not NULL) has looked at the state before; a fault since then is known only here: the kill clears it. */
        if (ev != NULL && st >= PL330_ST_FAULTING)
            ((struct pl330_data *)dev->data)->ctlr.ch[chan].result = KW_EIO;
        /* DMAKILL is also the only way out of Faulting. */
        if (st != PL330_ST_KILLING && st != PL330_ST_COMPLETING && pl330_exec(base, PL330_DBG_KILL(chan), 0u) != KW_OK)
            return KW_ETIMEOUT;
        if (kw_reg_poll32(base + PL330_CSR(chan), PL330_CSR_STATE, PL330_ST_STOPPED, PL330_POLL_US) != KW_OK)
            return KW_ETIMEOUT;
    }
    /* Stopped is 0, and so is every register of a controller that lost its clock or its power: then nothing says that the
     * thread has stopped. CRD is never 0. */
    if (kw_reg_read32(base + PL330_CRD) == 0u)
        return KW_ETIMEOUT;
    /* After Stopped, so that a DMASEV which raced the kill is gone too. INTMIS shows an event only while its INTEN bit is 1,
     * and only then INTCLR works. */
    e = kw_reg_read32(base + PL330_INTMIS) & KW_BIT(chan);
    if (e != 0u)
        kw_reg_write32(base + PL330_INTCLR, e);
    if (ev != NULL)
        *ev = e;
    return KW_OK;
}

/* DMAGO: starts channel thread chan at its program. The last DMAGO of the channel was taken, and its bit in `late` is 0. KW_OK,
 * KW_ETIMEOUT (nothing was written) or KW_EIO. After an error the thread does not run the program and never will; if that is not
 * certain, because the DMAGO was not taken in time, or the thread runs and does not stop, the transfer counts as started: its
 * buffers belong to the controller until a stop is confirmed. */
static int pl330_go(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t pbus = d->prog_bus + chan * PL330_PROG_BYTES;
    int r;

    r = pl330_exec(base, PL330_DBG_GO(chan, d->ns), pbus);
    if (r == KW_ETIMEOUT)
        return r;
    if (r == KW_EBUSY) {
        /* The DMAGO is pending and may be taken at any time. The transfer counts as started: channel, program and the
         * buffers of the consumer stay with the controller until a stop finds the debug interface free. It shall find a
         * program that ends at once; a thread that started before this byte changed runs the transfer to its end. */
        kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->prog[chan][0] = 0x00u;                               /* DMAEND */
        kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->late |= (uint8_t)KW_BIT(chan);
        return KW_OK;
    }
    if ((kw_reg_read32(base + PL330_FSRD) & 1u) == 0u)
        return KW_OK;
    (void)pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u);         /* the manager refused the DMAGO */
    return pl330_kill(dev, chan, NULL) == KW_OK ? KW_EIO : KW_OK;
}

/* Stopped is the only state in which the program may be rewritten and DMAGO is not ignored. After its event a thread still
 * has to execute DMAEND: give it a moment, then kill. */
static int pl330_settle(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t csr = cfg->res.base + PL330_CSR(chan);

    if ((kw_reg_read32(csr) & PL330_CSR_STATE) == PL330_ST_STOPPED ||
        kw_reg_poll32(csr, PL330_CSR_STATE, PL330_ST_STOPPED, PL330_END_US) == KW_OK)
        return KW_OK;
    return pl330_kill(dev, chan, NULL);
}

/* ---- how much is left ------------------------------------------------------------------------------- */

/* An operand of a program, at any address. */
static inline uint32_t pl330_imm(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Length of the running transfer: its end - the address operand of its program. */
static uint32_t pl330_len(const struct pl330_data *d, uint32_t chan)
{
    return d->end[chan] - pl330_imm(&d->prog[chan][((d->by_sar >> chan) & 1u) != 0u ? PL330_PROG_SAR_IMM : PL330_PROG_DAR_IMM]);
}

/* The register that follows the memory side: SARn for memory to peripheral, else DARn. */
static uintptr_t pl330_areg(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;

    return cfg->res.base + (((d->by_sar >> chan) & 1u) != 0u ? PL330_SAR(chan) : PL330_DAR(chan));
}

/* Program counter of the thread as an offset into its program. */
static uint32_t pl330_pc(const struct kw_device *dev, uint32_t chan)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;

    return kw_reg_read32(cfg->res.base + PL330_CPC(chan)) - (d->prog_bus + chan * PL330_PROG_BYTES);
}

/* Bytes left = end of the memory side - addr, the address that the thread has reached, + what may not be written yet although
 * the address counts it: never less than what is really left. `waits`: at addr or behind it the thread waited for a request,
 * and then all in front of addr is written. In every other state a peripheral transfer has one burst that may be loaded and
 * not written, a copy as many as the write queue holds. */
static uint32_t pl330_rest(const struct kw_device *dev, uint32_t chan, uint32_t addr, int waits)
{
    const struct pl330_cfg *cfg = dev->cfg;
    const struct pl330_data *d = dev->data;
    uint32_t len = pl330_len(d, chan), n = d->end[chan] - addr, ccr, burst;

    if (!waits) {
        ccr = d->prog[chan][PL330_PROG_CCR_IMM];
        burst = (((ccr >> 4) & 0xFu) + 1u) << ((ccr >> 1) & 7u);
        n += burst;
        if (((d->copy >> chan) & 1u) != 0u)
            n += burst * ((kw_reg_read32(cfg->res.base + PL330_CRD) >> 8) & 0xFu);
    }
    return n > len ? len : n;
}

static uint32_t pl330_state(uintptr_t base, uint32_t chan) { return kw_reg_read32(base + PL330_CSR(chan)) & PL330_CSR_STATE; }

/* Until the thread has executed its four moves, SARn and DARn hold the addresses of the transfer BEFORE this one (the end of
 * the same buffer, if it is used again): then the whole length is left. So it is behind a late DMAGO: the thread may not have
 * started, and its counter is that of the transfer before, too. */
static uint32_t pl330_left(const struct kw_device *dev, uint32_t chan)
{
    if (KW_DMA_SLOT(PL330_ANY_CLOSED, dev, chan, PL330_SLOTS) != KW_OK)
        return 0u;

    const struct pl330_cfg *cfg = dev->cfg;
    uintptr_t base = cfg->res.base;
    uint32_t addr;

    if ((kw_reg_read32(base + PL330_INTMIS) & KW_BIT(chan)) != 0u)
        return 0u;                              /* complete, and the handler has not run yet */
    if ((((const struct pl330_data *)dev->data)->late & KW_BIT(chan)) != 0u ||
        pl330_pc(dev, chan) < PL330_PROG_BODY)  /* the counter first, the address afterwards, the state last */
        return pl330_len(dev->data, chan);
    addr = kw_reg_read32(pl330_areg(dev, chan));
    return pl330_rest(dev, chan, addr, pl330_state(base, chan) == PL330_ST_WAIT_PERIPH);
}

/* ---- operations of the class ------------------------------------------------------------------------ */

int pl330_hw_init(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t id, cr0, crd, nch, nev, lines, share, n, c;
    int r = KW_DMA_LIFE(PL330_ANY_CLOSED, dev, KW_DMA_LIFE_START);

    if (r != KW_OK)
        return r;
    r = kw_clk_enable(&cfg->res.clk);
    if (r != KW_OK)
        return r;
    id = kw_dma_id4(base + PL330_PERIPH_ID0);
    r = KW_ENODEV;
    if ((id & PL330_ID_MASK) != PL330_ID_VALUE)
        goto fail;
    r = KW_ENOTSUP;
    if (((id >> 20) & 0xFu) == 0u)
        goto fail;                              /* r0p0: its errata need changes this driver does not have */
    cr0 = kw_reg_read32(base + PL330_CR0);
    crd = kw_reg_read32(base + PL330_CRD);
    nch = ((cr0 >> 4) & 7u) + 1u;
    nev = ((cr0 >> 17) & 0x1Fu) + 1u;
    d->nperiph = (uint8_t)((cr0 & 1u) != 0u ? ((cr0 >> 12) & 0x1Fu) + 1u : 0u);
    d->ns = (uint8_t)((cr0 >> 2) & 1u);
    /* MFIFO lines per channel of the hardware; one line is kept for a destination that is not bus-aligned. No division: the
     * helper of libgcc is not worth a call.
     * A line holds a bus word, but units for a fixed address that are narrower than the bus are not packed: each of them takes
     * a line of its own. kw_dma_burst() is asked without a direction, so no burst has more units than the share has lines. */
    lines = ((crd >> 20) & 0x3FFu) + 1u;
    for (share = 0u; lines >= nch; lines -= nch)
        share++;
    for (n = 16u; n > 1u && n > share; n >>= 1)
        ;
    d->ctlr.bursts = (uint8_t)(2u * n - 1u);    /* 1, 2, 4 .. n units, n at most 16, as far as they fit: */
    d->ctlr.burst_bytes = (uint16_t)((share > 1u ? share - 1u : 1u) << (crd & 7u));

    r = KW_EIO;
    if (pl330_debug_idle(base) != KW_OK)        /* an instruction that somebody left pending would start a thread later */
        goto fail;
    if ((kw_reg_read32(base + PL330_FSRD) & 1u) != 0u && pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u) != KW_OK)
        goto fail;
    for (c = 0u; c < nch; c++)                  /* whatever was left running or faulted */
        if (pl330_kill(dev, c, NULL) != KW_OK)
            goto fail;
    if (d->prog_bus == 0u) {                    /* once, and the last step that can fail: mapped until remove */
        r = kw_dma_map(d->prog, sizeof d->prog, KW_DMA_TO_DEVICE, &d->prog_bus);
        if (r != KW_OK)
            goto fail;
    }
    n = nch < nev ? nch : nev;
    if (n > PL330_SLOTS)
        n = PL330_SLOTS;
    kw_reg_write32(base + PL330_INTCLR, kw_reg_read32(base + PL330_INTEN));     /* while the old enables are set */
    kw_reg_write32(base + PL330_INTEN, (1u << n) - 1u);     /* events 0 .. n-1 are interrupts, for good */
    kw_reg_write32(base + PL330_INTCLR, (1u << n) - 1u);    /* an event that was pending without its enable */
    d->ctlr.nchan = (uint8_t)n;
    d->ctlr.marks = KW_DMA_M_ON;
    return KW_OK;
fail:
    kw_clk_disable(&cfg->res.clk);
    return r;
}

static int pl330_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl)
{
    int r = KW_DMA_ISSUE(PL330_ANY_CLOSED, dev, chan, x, wl, PL330_CLOSED_LO, PL330_CLOSED_HI);
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t pbus = d->prog_bus + chan * PL330_PROG_BYTES, bit = 1u << chan;

    if (r != KW_OK)
        return r;
    if ((x->dir != KW_DMA_MEM_TO_MEM && d->ctlr.ch[chan].req >= d->nperiph) ||
        wl > (kw_reg_read32(cfg->res.base + PL330_CRD) & 7u))           /* log2 of the bus bytes */
        return KW_EINVAL;
    /* The debug interface may be busy with an instruction for another channel. This one has no DMAGO pending, else it would be
     * busy. The thread: it may still have its DMAEND to execute. */
    r = pl330_debug_idle(cfg->res.base);
    if (pl330_settle(dev, chan) != KW_OK)
        return KW_EBUSY;
    if (r != KW_OK)
        return r;
    kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
    r = pl330_build(dev, chan, x, wl);
    kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);   /* also the barrier before DBGCMD */
    if (r != KW_OK)
        return r;
    if (x->dir == KW_DMA_MEM_TO_DEV) {
        d->end[chan] = x->src + x->len;
        d->by_sar |= (uint8_t)bit;
    } else {
        d->end[chan] = x->dst + x->len;
        d->by_sar &= (uint8_t)~bit;
    }
    d->copy = (uint8_t)(x->dir == KW_DMA_MEM_TO_MEM ? d->copy | bit : d->copy & ~bit);
    return pl330_go(dev, chan);
}

static int pl330_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left)
{
    if (KW_DMA_SLOT(PL330_ANY_CLOSED, dev, chan, PL330_SLOTS) != KW_OK)
        return KW_EGUARD;

    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base, areg = pl330_areg(dev, chan);
    /* Before the kill: afterwards the thread is Stopped and its program counter means nothing. In this order: an address that is
     * read behind the four moves is one of this transfer, and a thread that waits after that has written all in front of it. */
    uint32_t pc = pl330_pc(dev, chan);
    uint32_t a0 = kw_reg_read32(areg);
    uint32_t st = pl330_state(base, chan);
    uint32_t late = d->late & KW_BIT(chan), a1, ev, n;
    int r;

    if (late != 0u && pl330_debug_idle(base) != KW_OK)
        return KW_ETIMEOUT;                     /* nothing is confirmed while the debug interface holds the DMAGO */
    r = pl330_kill(dev, chan, &ev);
    if (r != KW_OK)
        return r;
    /* The transfer had ended with a fault. Or its DMAGO was late: the thread found DMAEND, or ran a part of the program, and how
     * much it moved is unknown. */
    if (late != 0u || st >= PL330_ST_FAULTING) {
        d->late &= (uint8_t)~KW_BIT(chan);
        return KW_EIO;
    }
    a1 = kw_reg_read32(areg);
    if (ev != 0u) {
        n = 0u;                                 /* the program had passed DMAWMB and DMASEV: all is written */
    } else if (st == PL330_ST_STOPPED || st == PL330_ST_KILLING) {
        /* A thread that stops without its event was killed by a stop which had given up on it. Nobody has seen how far it had
         * come, and its address may still be that of the transfer before: nothing counts as written. */
        n = pl330_len(d, chan);
    } else if (pc < PL330_PROG_BODY) {          /* the moves had not run: an address of the transfer before, unless it changed */
        n = a1 == a0 ? pl330_len(d, chan) : pl330_rest(dev, chan, a1, 0);
    } else if (st == PL330_ST_WAIT_PERIPH) {    /* what the thread has done since then may be written or not */
        n = pl330_rest(dev, chan, a0, 1);
    } else {
        n = pl330_rest(dev, chan, a1, 0);
    }
    *left = n;
    return KW_OK;
}

#if KW_CFG_DMA_CYCLIC
/* The last look before the program of a ring runs once more: its operands lie in RAM, and somebody may have changed them. KW_OK or
 * KW_EGUARD. */
static int pl330_again(const struct kw_device *dev, uint32_t chan)
{
#if PL330_ANY_CLOSED
    const struct pl330_data *d = dev->data;
    const uint8_t *p = d->prog[chan];
    const uint32_t ccr = pl330_imm(p + PL330_PROG_CCR_IMM);
    struct kw_dma_xfer y = { .src = pl330_imm(p + PL330_PROG_SAR_IMM), .dst = pl330_imm(p + PL330_PROG_DAR_IMM), .len = pl330_len(d, chan) };

    y.dir = ((d->copy >> chan) & 1u) != 0u ? KW_DMA_MEM_TO_MEM : ((d->by_sar >> chan) & 1u) != 0u ? KW_DMA_MEM_TO_DEV : KW_DMA_DEV_TO_MEM;
    y.flags = (uint8_t)(((ccr & 1u) == 0u ? KW_DMA_F_SRC_FIXED : 0u) | ((ccr & (1u << 14)) == 0u ? KW_DMA_F_DST_FIXED : 0u));
    return KW_DMA_REISSUE(PL330_ANY_CLOSED, dev, chan, &y, (ccr >> 1) & 7u, PL330_CLOSED_LO, PL330_CLOSED_HI);
#else
    (void)dev; (void)chan;
    return KW_OK;
#endif
}
#endif

/* Interrupt handler for every line: the event lines and irq_abort. Returns 1 only if it ended a transfer, reported a round of
 * a ring, or removed a fault. */
static int pl330_isr(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    uint32_t key, ev, flt, c;
    int n = 0, stuck = 0;

    key = kw_drv_spin_lock(&d->ctlr.lock);
    if ((d->ctlr.marks & KW_DMA_M_ON) == 0u) {              /* suspended since the caller looked: no clock */
        kw_drv_spin_unlock(&d->ctlr.lock, key);
        return 0;
    }
    ev = kw_reg_read32(base + PL330_INTMIS);
    flt = kw_reg_read32(base + PL330_FSRC);
    if (ev != 0u)
        kw_reg_write32(base + PL330_INTCLR, ev);            /* exactly what was read */
    d->late &= (uint8_t)~(ev | flt);                        /* these threads did start, and in time */
    for (c = 0u; c < d->ctlr.nchan; c++) {
        if (((ev | flt) & KW_BIT(c)) == 0u)
            continue;
        if ((flt & KW_BIT(c)) != 0u) {
#if KW_CFG_DRIVER_DEBUG
            d->fault[0] = kw_reg_read32(base + PL330_FTR(c));   /* unknown after the kill */
            d->fault[1] = kw_reg_read32(base + PL330_CPC(c));
#endif
            /* The kill leaves Faulting, and irq_abort drops. One kill that is not confirmed means the debug interface is
             * stuck: do not wait for it again in this run. */
            if (stuck == 0 && pl330_kill(dev, c, NULL) == KW_OK)
                n = 1;
            else
                stuck = 1;
        }
        if (d->ctlr.ch[c].state != KW_DMA_CH_BUSY)
            continue;
        n = 1;
        if ((flt & KW_BIT(c)) != 0u) {
            kw_dma_complete(&d->ctlr, c, KW_EIO);
            continue;
        }
        kw_dma_complete(&d->ctlr, c, KW_OK);
#if KW_CFG_DMA_CYCLIC
        /* A ring: the same program again (a callback calls no kw_dma_*(), so the slot is still busy). A DMAGO that is late
         * leaves it busy and silent: the stop of the consumer answers KW_EIO. */
        if ((d->ctlr.ch[c].flags & KW_DMA_F_CYCLIC) != 0u &&
            (pl330_settle(dev, c) != KW_OK || pl330_again(dev, c) != KW_OK || pl330_go(dev, c) != KW_OK)) {
            d->ctlr.ch[c].flags = 0u;
            kw_dma_complete(&d->ctlr, c, KW_EIO);
        }
#endif
    }
    n = kw_dma_handled(&d->ctlr, n);
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    return n;
}

static int pl330_suspend(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t key;
    int r = KW_DMA_LIFE(PL330_ANY_CLOSED, dev, KW_DMA_LIFE_STOP);

    if (r != KW_OK)
        return r;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    r = kw_dma_busy(&d->ctlr) ? KW_EBUSY : KW_OK;
    if (r == KW_OK)
        d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (r == KW_OK)
        kw_clk_disable(&cfg->res.clk);          /* a thread may still have its DMAEND to execute: the resume kills it */
    return r;
}

static void pl330_remove(const struct kw_device *dev)
{
    const struct pl330_cfg *cfg = dev->cfg;
    struct pl330_data *d = dev->data;
    uint32_t key, on, c;
    int drained = 1;                            /* also with the clock off: no slot was busy then, so no DMAGO is pending */

    if (KW_DMA_LIFE(PL330_ANY_CLOSED, dev, KW_DMA_LIFE_STOP) != KW_OK)
        return;
    key = kw_drv_spin_lock(&d->ctlr.lock);
    on = d->ctlr.marks & KW_DMA_M_ON;
    if (on != 0u) {
        drained = pl330_debug_idle(cfg->res.base) == KW_OK;
        for (c = 0u; c < d->ctlr.nchan; c++)
            if (pl330_kill(dev, c, NULL) != KW_OK)
                drained = 0;
        kw_reg_write32(cfg->res.base + PL330_INTEN, 0u);
    }
    d->ctlr.nchan = 0u;
    d->ctlr.marks = 0u;
    kw_drv_spin_unlock(&d->ctlr.lock, key);
    if (drained != 0 && d->prog_bus != 0u) {    /* a controller that broke after its last release may still fetch */
        kw_dma_unmap(d->prog, sizeof d->prog, KW_DMA_TO_DEVICE, d->prog_bus);
        d->prog_bus = 0u;
    }
    if (on != 0u)
        kw_clk_disable(&cfg->res.clk);
}

const struct kw_dma_ops pl330_api = { .start = pl330_start, .stop = pl330_stop, .left = pl330_left };

const struct kw_driver kw_drv_pl330 = {
    .isr = pl330_isr, .probe = pl330_hw_init, .remove = pl330_remove, .suspend = pl330_suspend, .resume = pl330_hw_init,
    .api = &pl330_api,
};
