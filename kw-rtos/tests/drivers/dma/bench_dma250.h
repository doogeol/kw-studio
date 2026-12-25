/* What the bench of the DMA-250 lends to test_dma250.c besides dma_bench.h. */
#ifndef BENCH_DMA250_H
#define BENCH_DMA250_H

#include "dma250_model.h"
#include "ram_model.h"

/* Values for dma_bench_reset() above the two common ones. In the four from
 * DMA250_NO_CONTEXT_RAM on the probe or every transfer must fail. */
enum bench_dma250_variant {
    DMA250_NO_TRIGGERS = 2,         /* a build without trigger inputs */
    DMA250_BOOTED,                  /* channel 0 runs already when the driver comes */
    DMA250_OTHER_REVISION,
    DMA250_STALE_ERROR,             /* an earlier image has left a context error */
    DMA250_NO_CONTEXT_RAM,          /* nothing answers where the context memory should be */
    DMA250_TRUSTZONE,
    DMA250_OTHER_PRODUCT,
    DMA250_NEVER_STOPS,             /* channel 0 runs already and does not confirm a stop */
    DMA250_LEFT_FLAGS,              /* transfers of all channels have ended, and nobody has served their interrupts */
};

extern struct dma250_model bench_dma250;
extern struct ram_model bench_dma250_context;       /* the context memory, if the node has one */

/* 1: the clock of the controller runs; it always does when the node has no gated clock. An access of the driver to a
 * register while it does not run is a violation. */
int bench_dma250_clock(void);

#endif /* BENCH_DMA250_H */
