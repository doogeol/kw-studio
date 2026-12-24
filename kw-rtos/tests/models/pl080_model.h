/* Behavioural model of the Arm PrimeCell DMA controllers PL080 and PL081, written from their technical reference manuals: the
 * registers, the three kinds of transfer under the flow control of the controller, list items, and the two interrupt requests.
 * It reports what the manuals forbid; what they leave open is a knob. Not modelled, and a violation when a driver asks for it:
 * flow control by a peripheral, transfers between two peripherals, Halt, Lock, software requests, the test registers, different
 * widths or bursts on the two sides. */
#ifndef PL080_MODEL_H
#define PL080_MODEL_H

#include "kw_sim_model.h"

#define PL080_MODEL_SIZE        0x1000u     /* bytes of the register block */
#define PL080_MODEL_CHANNELS    8u          /* at the most */
#define PL080_MODEL_FIFO        4u          /* units in the FIFO of a channel */
#define PL080_MODEL_LINES       16u         /* request lines */

struct pl080_model_chan {
    uint32_t src, dst, lli;         /* registers; src and dst advance */
    uint32_t ctrl, cfg;             /* Control without the count, Configuration without the bit Active */
    uint32_t run;                   /* Configuration as it was at the start: the channel works by it until it is off */
    uint32_t left, unread;          /* units of the present block that are not written, not read yet */
    uint32_t burst;                 /* units that the request in service still covers */
    uint8_t  fifo[PL080_MODEL_FIFO][4];
    uint32_t fill;                  /* units in the FIFO, the oldest one first */
    uint32_t wait;                  /* ended: register accesses, aborting: ticks until the next thing happens */
    uint8_t  on;                    /* bit of DMACEnbldChns */
    uint8_t  ended;                 /* the terminal count of the block is given; next: the next item, or off */
    uint8_t  aborting;              /* E = 0 has been written, `on` is still 1 */
    uint8_t  written;               /* registers that have been written since the last start, one bit each */
};
struct pl080_model {
    const struct kw_sim_env *env;
    struct pl080_model_chan ch[PL080_MODEL_CHANNELS];
    uint32_t irq[3], req_first, nchan, id;
    uint32_t raw_tc, raw_err, config, sync;
    uint32_t echo;                  /* what the channel register that the last access has written held before, else 0 */
    uint32_t knob[8], count[8];
};

/* Power-on state.
 * cfg->irq: [0] the combined line, [1] terminal count, [2] error; 0: not wired.
 * cfg->param: [0] 0x80 PL080, 0x81 PL081; [1] first request line: request r drives level first + 2 r = "a whole burst can be
 * served" and level first + 2 r + 1 = "one unit can be served"; [2] PeriphID2, 0: 0x14; [3] PeriphID3, 0: 0x0A of a PL080, 0x00
 * of a PL081: number of channels in bits 2:0, bit 3 = two bus masters. */
void pl080_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops pl080_model_ops;
extern const struct kw_sim_model_desc pl080_model_desc;

/* How the hardware behaves where its manual is silent, and what a test wants from it. The value after the init in brackets. */
enum pl080_knob {
    PL080_KNOB_STEP,                /* units that a channel moves in one tick at the most [64] */
    PL080_KNOB_BUDGET,              /* units that all channels together may still write; ~0: no limit [~0] */
    PL080_KNOB_DISABLE_DELAY,       /* ticks until a channel is off after E = 0 has been written; the unit on the bus is still
                                     * written then. ~0: the controller ignores that write, now and for channels that wait. Any other
                                     * value ends such channels, too [0] */
    PL080_KNOB_TC_LEAD,             /* register accesses of the CPU between the terminal count of a block and what follows: the
                                     * next item, or the enabled bit falls. The next tick ends the time, too [0] */
    PL080_KNOB_ERRATUM_756021,      /* 1: a read of a global register right behind a write to a channel register has the bits that
                                     * this register held BEFORE the write in it as well [0] */
    PL080_KNOB_TC_EVERY_BLOCK,      /* 1: a block without the bit I raises the terminal count request, too [0] */
    PL080_KNOB_SREQ_EARLY           /* 1, erratum 313733: the request for one unit is served while a whole burst is owed [0] */
};
void pl080_model_set(struct pl080_model *m, enum pl080_knob knob, uint32_t value);

/* What has happened since the init. */
enum pl080_count {
    PL080_COUNT_TC_PULSES,          /* terminal count signals to a peripheral */
    PL080_COUNT_E_WRITES,           /* writes of E = 1 to a channel that was on, erratum 756020. Each is a violation, too */
    PL080_COUNT_CORRUPTED,          /* reads that the erratum 756021 has changed */
    PL080_COUNT_UNITS,              /* units written */
    PL080_COUNT_ITEMS,              /* list items fetched */
    PL080_COUNT_PROGRESS            /* grows with everything that happens in a tick */
};
uint32_t pl080_model_get(const struct pl080_model *m, enum pl080_count what);

#endif /* PL080_MODEL_H */
