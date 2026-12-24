/* Driver of the synthetic DMA controller "kw,sim-dma" (tests/models/simdma_model.h). The smallest complete driver of class
 * "dma": the common suite and the class core are tested with it, and it shows what a driver of the class has to do. */
#ifndef SIMDMA_H
#define SIMDMA_H

#include <kw/drivers/dma.h>

struct simdma_data {
    struct kw_dma_ctlr ctlr;            /* first: the class finds it here */
};

/* Brings the controller into its working state, whatever it did before: probe and resume. KW_OK; KW_ENODEV: something else
 * answers at the address; KW_EIO: a channel that was running does not stop. Boot or thread. */
int simdma_hw_init(const struct kw_device *dev);

#endif /* SIMDMA_H */
