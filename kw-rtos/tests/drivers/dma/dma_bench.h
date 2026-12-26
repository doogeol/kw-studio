/* The bench of the DMA tests: the simulated world around one controller, always the device with the label dma0.
 *
 * dma_suite.c holds the cases that every controller must pass. It knows the controller through this header only. Three
 * files belong to it:
 *     dma_bench.c           the part of the bench that is the same for every controller
 *     bench_<ip>.c          the controller model, its reset and its knobs ("each bench" below)
 *     test_<ip>.c           dma_bench_extra(): the cases of that controller alone
 * A test with a main() of its own, for example on the real kernel, uses the first two. dma.inc has the lists for
 * kw_add_host_test(), dmatest.overlay.dts the devices that every area shares; the overlay of a controller adds dma0 and the
 * property dmas of dmatest0. bench_simdma.c and simdma.overlay.dts are the example.
 *
 * One host thread uses the bench at a time, and none of it while a model runs. Hooks of the bus (kw_sim_at_access()) may call
 * it. */
#ifndef DMA_BENCH_H
#define DMA_BENCH_H

#include <stdint.h>
#include "dmadev_model.h"
#include "kw_sim_bus.h"

/* What the hardware build that dma_bench_reset() set up last can do, and what its driver must report. */
struct dma_bench_caps {
    uint32_t nchan;             /* channels the driver offers: of the model, at most KW_CFG_DMA_CHANNELS */
    uint32_t max_units;         /* longest transfer in units at burst 1 in this configuration, 0 = no limit */
    uint32_t ring_units;        /* longest ring in units, 0 = no limit */
    uint16_t burst_bytes;       /* bytes per burst, 0xFFFF = no limit */
    uint8_t  bursts;            /* bit of value b set = a peripheral burst of b units exists */
    uint8_t  max_width;         /* 4 or 8 */
    uint8_t  mem_chan;          /* channel for copies, and */
    uint8_t  dev_chan, dev_req; /* the channel and the request of dmadev0: as the node dmatest0 names them */
    uint8_t  dev_tx_req;        /* the request for the other direction, memory to dmadev0, on the same channel */
    uint8_t  lost_on_stop;      /* units that may be lost when a device-to-memory transfer is stopped */
    uint8_t  over_on_stop;      /* units a stopped transfer with a device may have written beyond len - left, */
    uint8_t  over_on_copy;      /* and a stopped copy */
    uint8_t  ring_by_irq;       /* 1: the interrupt handler starts every round of a ring */
    uint8_t  extra_us;          /* how much longer than KW_CFG_DMA_TIMEOUT_US a start or a stop may take */
};
extern struct dma_bench_caps dma_bench_caps;

/* ---- each bench: bench_<ip>.c ---- */

/* Power-on state of the whole world, then the probe of all devices: dma_bench_begin(), the controller model and
 * dma_bench_map(), the other models of this bench, dma_bench_caps, dma_bench_probe().
 * variant: 0 the normal build; 1 a derived build: other bursts if the controller can have them, and if it can be built so,
 * fewer channels than mem_chan needs, but dev_chan exists; above 1: free for test_<ip>.c. */
void dma_bench_reset(uint32_t variant);
/* The controller moves at most `units` more units, which happens before this returns if it can move them, and then waits: for
 * the next call, or for dma_bench_run(). 0: it waits from now on. */
void dma_bench_step(uint32_t units);
/* No limit any more, and virtual time goes on until the controller has nothing to do that it can do. Not for a ring that no
 * peripheral paces: it has always something to do. */
void dma_bench_run(void);
/* 1: the hardware never confirms a stop. 0: it does, also one that has been asked for before. */
void dma_bench_stuck(int on);

/* ---- test_<ip>.c ---- */

/* The cases of this controller. main() of dma_suite.c calls it behind the common ones. */
void dma_bench_extra(void);

/* ---- dma_bench.c, for the benches ---- */

/* The bus is reset, no device has been probed, the data of dma0 (data_size bytes) and of dmatest0 are zero, the peripheral
 * dma_bench_dev is at its address: units of 4 bytes, 16 units deep, threshold 1, on the request lines rx and rx + 1, tx and
 * tx + 1. */
void dma_bench_begin(uint32_t data_size, uint32_t rx, uint32_t tx);
/* Puts the model of the controller at `base`. Its accesses go through dma_bench_fault(), and it must have been initialised
 * with dma_bench_env. */
void dma_bench_map(uintptr_t base, uint32_t size, const struct kw_sim_model_ops *ops, void *model);
/* Probes all devices, the early ones first. */
void dma_bench_probe(void);
/* The environment for the model of the controller: that of the bus, but dma_bench_fail() can refuse an access of the model,
 * which then gets -1 without a violation, a bus error; and it counts for the two functions below. */
extern const struct kw_sim_env dma_bench_env;

/* ---- dma_bench.c, for the tests ---- */

/* The peripheral at the other end of dev_chan. */
extern struct dmadev_model dma_bench_dev;
/* 1: the interrupt lines of the controller are masked, as if its handler were held back. 0: they are on, and what is pending
 * is delivered. The state after a reset is 0. */
void dma_bench_hold(int on);
/* 1 if the controller drives one of its interrupt lines, masked or not. */
int  dma_bench_line(void);
/* Data accesses of the controller to [bus, bus + len) end with a bus error; len 0: none. */
void dma_bench_fail(uint32_t bus, uint32_t len);
/* Bytes that the controller has written to memory or to the peripheral since dma_bench_mark(). */
uint32_t dma_bench_written(void);
void dma_bench_mark(void);
/* No access of the controller may meet [base, base + size), whoever has started the transfer: a judge that knows nothing of the
 * checks of class and driver. Each access is a violation and moves nothing. For one reset; at most 8 blocks. */
void dma_bench_closed(uint32_t base, uint32_t size);
/* Such accesses since the reset. */
uint32_t dma_bench_trespasses(void);
/* Accesses of the controller that the bus has refused since the reset: outside every live mapping. Each is a violation, too. */
uint32_t dma_bench_refused(void);

/* Faults of the register interface of the controller, from its n-th register access from now on (n >= 1). They and the count
 * survive dma_bench_reset(), so a fault can hit the probe. */
enum dma_bench_fault {
    DMA_FAULT_NONE,
    DMA_FAULT_ZEROS,                /* reads give 0; writes arrive */
    DMA_FAULT_ONES,                 /* reads give all ones; writes arrive */
    DMA_FAULT_DEAF,                 /* reads work, writes are lost */
    DMA_FAULT_OTHER                 /* reads give an unrelated number: another IP stands at this address */
};
void dma_bench_fault(enum dma_bench_fault what, uint32_t n);
/* Register accesses of the CPU to the controller since the last dma_bench_fault(): all of them, writes only. */
uint32_t dma_bench_accesses(void);
uint32_t dma_bench_writes(void);

#endif /* DMA_BENCH_H */
