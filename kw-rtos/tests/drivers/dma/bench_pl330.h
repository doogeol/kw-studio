/* What test_pl330.c gets from the bench of the DMA-330 besides dma_bench.h. */
#ifndef BENCH_PL330_H
#define BENCH_PL330_H

#include "devicetree_generated.h"
#include "pl330_model.h"

/* Enables of the clock of the controller that wait for their disable: 1 while its driver uses it, if it has a clock. */
#if KW_DT_CLASS_CLOCK
#include "dmaclk.h"
#define BENCH_PL330_CLOCKS  dmaclk_enables
#else
#define BENCH_PL330_CLOCKS  0
#endif

extern struct pl330_model bench_pl330;

/* A build of the hardware, for dma_bench_reset(BENCH_PL330_CUSTOM). */
struct bench_pl330_build {
    uint32_t nchan, nperiph, nevents;       /* channels, request interfaces, events */
    uint32_t ns;                            /* 1: the manager is non-secure */
    uint32_t lines, bus;                    /* MFIFO lines; bytes of the data bus */
    uint32_t rev;                           /* 0 = r0p0 .. 3 = r1p2 */
};
#define BENCH_PL330_CUSTOM  2u
extern struct bench_pl330_build bench_pl330_custom;

/* Called by dma_bench_reset() between the power-on of the model and the probe, unless NULL. The test sets it back. */
extern void (*bench_pl330_prepare)(struct pl330_model *m);

#endif /* BENCH_PL330_H */
