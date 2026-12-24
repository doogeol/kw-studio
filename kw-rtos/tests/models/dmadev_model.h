/* Behavioural model of a SYNTHETIC peripheral that raises DMA requests, "kw,sim-dmadev": a receive and a transmit FIFO
 * behind one data register, as a UART or an SPI controller has them. It is the peripheral of the DMA tests: it reports every
 * access that no request has asked for. */
#ifndef DMADEV_MODEL_H
#define DMADEV_MODEL_H

#include "kw_sim_model.h"

#define DMADEV_DATA     0x00u       /* FIFO, accesses of one unit: a read takes from the receive FIFO, a write adds to the transmit
                                     * FIFO */
#define DMADEV_CTRL     0x04u       /* RW 32, reset value 0 but for the threshold */
#define DMADEV_CTRL_RX_REQ      0x01u           /* raise requests for the receive FIFO */
#define DMADEV_CTRL_TX_REQ      0x02u           /* raise requests for the transmit FIFO */
#define DMADEV_CTRL_THRESHOLD   0xFF00u         /* units of one burst request, 1 to the depth of the FIFO */
#define DMADEV_STATUS   0x08u       /* 32, write 1 to clear; the interrupt line is high while a bit is set */
#define DMADEV_STATUS_ERR       0x01u           /* the peripheral has seen an error: dmadev_error() */
#define DMADEV_SIZE     0x10u       /* bytes of the register block */

#define DMADEV_DEPTH_MAX 128u       /* units in each FIFO at the most */

/*
 * Request lines. Each direction drives a pair of levels: line n = "a whole burst can be served", line n + 1 = "one unit can
 * be served". Receive: at least threshold units, at least one unit in the FIFO; transmit: the same of the free places.
 * They follow every access and every call below at once.
 */
struct dmadev_fifo {
    uint32_t unit[DMADEV_DEPTH_MAX];
    uint32_t first, fill;           /* units */
    uint32_t line;                  /* first of its two request lines */
    uint8_t  on;
};
struct dmadev_model {
    const struct kw_sim_env *env;
    struct dmadev_fifo rx, tx;
    uint32_t width, depth, threshold;       /* bytes of a unit; units; units */
    uint32_t irq, status;
    uint32_t reads, writes, unpaced;
    uint8_t  singles;
};

/* Power-on state. cfg->param: [0] bytes of a unit (1, 2, 4), [1] depth of each FIFO in units, [2] threshold in units, [3] and
 * [4] the first request line of the receive and of the transmit direction; cfg->irq[0]: interrupt line. */
void dmadev_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops dmadev_model_ops;
extern const struct kw_sim_model_desc dmadev_model_desc;

/* For the test, which stands for the world behind the peripheral. `m`: struct dmadev_model. */

/* Another unit, depth and threshold, as if the peripheral had been built so: both FIFOs are emptied, the counters stay. */
void dmadev_shape(struct dmadev_model *m, uint32_t width, uint32_t depth, uint32_t threshold);
/* Data arrive: `units` units from data, least significant byte first. Returns how many had room. */
uint32_t dmadev_feed(struct dmadev_model *m, const void *data, uint32_t units);
/* Data leave: at most max_units units of the transmit FIFO go to buf. Returns their number. */
uint32_t dmadev_drain(struct dmadev_model *m, void *buf, uint32_t max_units);
/* Switches the requests on or off, as a driver does with DMADEV_CTRL. */
void dmadev_requests(struct dmadev_model *m, int rx_on, int tx_on);
/* 0: a peripheral that never raises the request for one unit. 1, as after the init: it does. */
void dmadev_singles(struct dmadev_model *m, int on);
/* The peripheral reports an error of its own: DMADEV_STATUS_ERR. */
void dmadev_error(struct dmadev_model *m);
/* Units since the init. */
enum dmadev_what {
    DMADEV_READS,                   /* taken from the receive FIFO through the register */
    DMADEV_WRITES,                  /* added to the transmit FIFO through the register */
    DMADEV_UNPACED                  /* accesses that found the FIFO empty or full: moved without a request. Each is a violation */
};
uint32_t dmadev_count(const struct dmadev_model *m, enum dmadev_what what);

#endif /* DMADEV_MODEL_H */
