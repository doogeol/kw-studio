/* "kw,sim-dmatest": the driver of the FIFO peripheral dmadev0 (tests/models/dmadev_model.h). It is written as every
 * consumer of class "dma" is: kw_dma_request() and kw_dma_burst() in the probe, one transfer per operation, the outcome from
 * kw_dma_stop() alone. It names no controller: the same source runs on all of them. */
#ifndef DMATEST_H
#define DMATEST_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>

/* ---- class "test" ---- */
struct kw_test_ops {
    int (*read)(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left);
};

/* Receives units of 4 bytes into buf, aligned and padded for DMA (KW_DMA_BUF()). *left, always written: the bytes that did not
 * arrive, the whole length when it is not known. KW_OK; KW_ETIMEOUT: the bytes in front of *left are in buf; KW_EIO: the
 * controller or the peripheral reported an error, or the controller did not stop; KW_ENOTSUP: this device uses no DMA (any
 * more); KW_ENODEV: it is not ready. Thread or boot. */
KW_THIN int kw_test_read(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left);
#ifndef KW_MODULE_BUILD
KW_THIN int kw_test_read(const struct kw_device *dev, void *buf, uint32_t units, uint32_t timeout_us, uint32_t *left)
{
    return KW_API(dev, struct kw_test_ops)->read(dev, buf, units, timeout_us, left);
}
#endif

#define DMATEST_DEPTH 16u           /* units in the FIFO of the peripheral */

struct dmatest_data {
    struct kw_drv_wait wait;
    kw_drv_mutex_t lock;            /* one operation at a time */
    kw_drv_spin_t irq_lock;         /* registers of the peripheral and `wait`; taken inside the lock of the controller */
    int32_t dev_status;             /* what the peripheral reported in this operation */
    uint8_t burst;                  /* units per request, for the threshold and for every transfer */
    uint8_t dma_dead;               /* the controller did not stop: its channel has been given back, no DMA any more */
    uint8_t claimed;                /* DMATEST_* bits */
    uint32_t callbacks;             /* for the test: completions reported to the consumer */
    uint32_t bus;                   /* for the test: address of the last mapping */
};

/* ---- knobs of the test ---- */
#define DMATEST_DEV 1u              /* the probe claims the channel "dev", as a driver does */
#define DMATEST_MEM 2u              /* and the channel "mem" */
extern uint32_t dmatest_claims;     /* read by the probe. 0: the test uses the channels itself */
extern int dmatest_blind;           /* 1: the service function of the wait does not poll the controller, a mistake */

#endif /* DMATEST_H */
