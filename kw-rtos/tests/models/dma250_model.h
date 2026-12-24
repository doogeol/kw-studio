/* Behavioural model of the Arm CoreLink DMA-250, a build without the TrustZone extension, written from its technical
 * reference manual. Where the manual is silent the model is stricter than the hardware may be: what it does not describe is
 * a violation, so that a driver never depends on it.
 *
 * Violations, among others: an access that is not 32 bits wide; a frame of a channel that does not exist; a channel frame
 * before the context memory is set up; a register that is locked while its channel is enabled; a reserved bit written 1;
 * NSEC_STATUS bits 18 and 19 written (they resume or cancel what somebody else has requested); an address that does not
 * advance with any attribute but Device and single transfers.
 *
 * Not modelled: the physical channels, only their arbitration by priority; the shape of bursts; the loss of state in the low
 * power states; the four-phase handshake of a trigger, which here is a level. Not modelled, and a violation when a driver
 * asks for it: command links, software triggers, trigger outputs, GPO, pause, DISABLECMD, CLEARCMD, the requests to all
 * channels, command triggers, peripheral flow control, triggers on both sides, a finite number of restarts. */
#ifndef DMA250_MODEL_H
#define DMA250_MODEL_H

#include "kw_sim_model.h"

#define DMA250_MODEL_CHANNELS   32u
#define DMA250_MODEL_FIFO       4u          /* entries at the most */
#define DMA250_MODEL_SIZE       0x4000u     /* bytes of the register block */
#define DMA250_MODEL_CONTEXT    64u         /* bytes of context memory per channel */
#define DMA250_MODEL_IIDR       0x2500043Bu

struct dma250_model_chan {
    /* registers; src, dst, nsrc and ndst (the halves of CH_XSIZE) advance */
    uint32_t status, intren, ctrl, src, dst, nsrc, ndst, srccfg, dstcfg, inc, srctrig, dsttrig, autocfg, linkaddr, errinfo, chcfg;
    uint32_t src0, dst0, n0;            /* what a restart begins with */
    uint8_t  fifo[DMA250_MODEL_FIFO][8];
    uint32_t first, fill;               /* units read and not written */
    uint32_t block;                     /* units left of the request that is being served */
    uint32_t stop_ticks;                /* until a stop is confirmed; counts only while `stopping` */
    uint8_t  valid;                     /* its context has been set up */
    uint8_t  enabled, stopping, checked, ending;
};

struct dma250_model {
    const struct kw_sim_env *env;
    struct dma250_model_chan ch[DMA250_MODEL_CHANNELS];
    uint32_t irq_comb, irq_chan, nchan, bus_log2, ntrig, tz, req_first, tied, fifo;
    uint32_t iidr;                      /* DMA250_MODEL_IIDR after the init */
    uint32_t ctrl, status, cntxbase, chptr, statusptr;
    uint32_t context_writes;            /* writes of CNTXBASE */
    uint32_t budget;                    /* units it may still write; ~0: no limit */
    uint64_t progress;
    uint32_t stop_delay;                /* ticks; ~0: never */
    uint8_t  init_pending, context_dead, eager, done_early, single_only, cfgerr;
    uint32_t context_hit;               /* bit n: the next context access of channel n fails */
};

/* Power-on state. cfg->irq: [0] the combined line, [1] the line of channel 0, that of channel n is irq[1] + n; 0: not wired.
 * cfg->param: [0] channels, 1 to 32; [1] log2 of the bytes of the data bus; [2] channels whose trigger inputs are wired, the
 * first ones, at most 16; 0: a build without triggers; [3] 1: a build with TrustZone; [4] first request line; [5] 1: the
 * context memory is tied off, else CNTXBASE sets it up; [6] entries of the FIFO; [7] 1: channel 0 runs at reset.
 * Channel n uses four request lines from param[4] + 4 n: source block, source unit, destination block, destination unit. */
void dma250_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops dma250_model_ops;
extern const struct kw_sim_model_desc dma250_model_desc;

/* ---- knobs. After the init: no limit, a stop takes one tick, everything else 0 ---- */

/* From now on the model writes at most `units` units, all channels together; ~0: no limit. It reads ahead of that as far as
 * the FIFO goes. */
void dma250_model_budget(struct dma250_model *m, uint32_t units);
/* Ticks until a stop is confirmed, those that wait included; ~0: never. From the request on the channel moves nothing. */
void dma250_model_stop_delay(struct dma250_model *m, uint32_t ticks);
/* 1: a copy between memories runs to its end inside the write that enables it. */
void dma250_model_eager(struct dma250_model *m, int on);
/* 1: STAT_DONE is there one tick before ENABLECMD falls. */
void dma250_model_done_early(struct dma250_model *m, int on);
/* 1: the peripherals ask for single units only: a level that means a block is presented as a single request. */
void dma250_model_single_only(struct dma250_model *m, int on);
/* The next command fails its configuration check. */
void dma250_model_cfgerr(struct dma250_model *m);
/* The next access to the context memory of channel n, which must be enabled, fails. The channel raises STAT_ERR and the unit
 * STAT_CTXERR; while that is set every enabled channel is stopped and raises STAT_STOPPED alone. */
void dma250_model_ctxerr(struct dma250_model *m, uint32_t n);
/* Fills every register of a disabled channel with values that are wrong for any transfer: a driver that trusts one shows. */
void dma250_model_poison(struct dma250_model *m, uint32_t n);
/* A number that has changed when a tick did something. */
uint64_t dma250_model_progress(const struct dma250_model *m);

#endif /* DMA250_MODEL_H */
