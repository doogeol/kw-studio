/* Behavioural model of the MODEL SPI controller "kw,placeholder-spi". It describes no real hardware: its registers are those
 * of drivers/spi/xspi.h, invented for the simulation. Written from their description, not from the driver.
 *
 * Time. A byte takes 8 / lines clocks of SCK, rounded down to whole microseconds: above 8 million bytes per second it takes
 * none. While a request line to a DMA controller is enabled at most half a FIFO passes in one tick(), so that a DMA
 * model, which moves data in its own tick() only, is served in time as the real one would be. */
#ifndef XSPI_MODEL_H
#define XSPI_MODEL_H

#include "kw_regfile.h"
#include "spi_slave.h"

#define XSPI_MODEL_CS   8u
#define XSPI_MODEL_FIFO 32u
#define XSPI_MODEL_SIZE 0x20u               /* bytes of the register block */

struct xspi_fifo {
    uint8_t b[XSPI_MODEL_FIFO];
    uint32_t head, n;
};
struct xspi_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[6];
    uint32_t clock_hz;                  /* input clock */
    uint32_t lines, depth, rxdis;       /* what this instance has: data lines, bytes in each FIFO, CTRL.RXDIS */
    uint32_t req[2];                    /* request line of the receive and the transmit FIFO + 1; 0: not wired */
    struct spi_slave *slave[XSPI_MODEL_CS];
    uint32_t closed;                    /* bit n: nobody may select line n now; whoever does is a violation */
    struct xspi_fifo rx, tx;
    uint64_t done_at;                   /* end of the byte on the wire */
    uint8_t busy, shift, stuck, lost;   /* a byte is on the wire; what comes in with it */
    uint8_t ovr;                        /* STATUS.RXOVR */
    uint32_t lose;                      /* the n-th chip-select cycle from now does not reach the device, and no byte of it ends */
    /* Faults of the request lines: [0] receive, [1] transmit. */
    uint32_t stop_after[2];             /* the line stays low once the DMA controller has moved so many bytes; ~0 after the init */
    uint32_t hold[2];                   /* the line stays low until so many more bytes have been on the wire */
    uint32_t served[2];                 /* bytes that the DMA controller has moved */
    uint32_t setups;                    /* writes of CLKDIV */
    uint32_t selects, bytes;            /* chip-select cycles, bytes on the wire */
    uint32_t overruns;                  /* bytes lost because the receive FIFO was full */
    uint64_t clocks;                    /* SCK periods */
    uint32_t trace;                     /* a hash over all that has been on the wire: selects with mode, rate and number, and for every
                                         * clock the lines, who drove them and their levels */
};
extern const struct kw_sim_model_ops xspi_model_ops;
extern const struct kw_sim_model_desc xspi_model_desc;
/* Power-on state. cfg->param[0]: input clock in Hz; param[1]: data lines, 0 = 1; param[2]: bytes in each FIFO, 0 = 16; param[3]:
 * 1 = without CTRL.RXDIS; param[4], param[5]: request lines of the receive and the transmit FIFO + 1, 0 = none; link[0],
 * link[1]: struct spi_slave * of the devices at chip select 0 and 1. */
void xspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts a device at a chip select. */
void xspi_model_attach(struct xspi_model *m, uint32_t cs, struct spi_slave *s);
/* Faults. kill: power is gone, reads give all ones; freeze: nothing changes any more. Both also from a hook of the bus. The
 * member stuck = 1: no byte ends any more. */
void xspi_model_kill(void *model);
void xspi_model_freeze(void *model);

#endif /* XSPI_MODEL_H */
