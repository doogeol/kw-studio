/* What the bench of the PL080 and the PL081 lends to its own tests, beyond dma_bench.h. */
#ifndef BENCH_PL080_H
#define BENCH_PL080_H

#include "clk_reg_model.h"
#include "pl080_model.h"

extern struct pl080_model pl080_hw;     /* the controller; dma_bench_reset() makes a new one with all knobs at rest */
extern struct clk_reg_model pl080_clk;  /* the clock controller in front of it */
int pl080_clock_on(void);               /* 1: the bus clock of the controller runs */

/* Variants of dma_bench_reset(), builds of the hardware: 0 is what the devicetree says, with the combined interrupt line. */
#define PL080_BENCH_4_CHANNELS  1u      /* a PL080 with four channels; the PL081 stays as it is */
#define PL080_BENCH_TWO_LINES   2u      /* the terminal count line and the error line are wired, not the combined one */
#define PL080_BENCH_OTHER_PART  3u      /* a PL081 where the devicetree says PL080, and the other way round */
#define PL080_BENCH_ONE_MASTER  4u      /* a PL080 with one bus master */
#define PL080_BENCH_16_CHANNELS 5u      /* PeriphID3 reports more channels than there are registers for */
#define PL080_BENCH_REVISION_0  6u      /* another revision in PeriphID2 */

/* The knobs that every dma_bench_reset() sets, hence the hardware under all cases, the common ones included. With
 * PL080_BENCH_ERRATA=1 they begin with everything at once that real hardware may do: the erratum of the reads, a terminal count
 * request at the end of every block, time between a terminal count and what follows, a stop that takes two ticks. */
struct pl080_bench_knobs { uint32_t erratum_756021, tc_every_block, tc_lead, disable_delay; };
extern struct pl080_bench_knobs pl080_bench_knobs;
/* Reads that the erratum 756021 has changed, in all worlds before the present one. */
extern uint32_t pl080_bench_corrupted;

#endif /* BENCH_PL080_H */
