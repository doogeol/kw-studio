/* Behavioural model of the MODEL SPI controller "kw,placeholder-qspi": whole commands of memory chips. It describes no real
 * hardware: its registers are those of drivers/spi/xqspi.h, invented for the simulation. Written from their description, not
 * from the driver.
 *
 * Time as in xspi_model.h: a byte takes 8 / lines clocks of SCK, rounded down to whole microseconds; while the request line is
 * enabled at most half a FIFO passes in one tick(). The members that both models have carry the same names. */
#ifndef XQSPI_MODEL_H
#define XQSPI_MODEL_H

#include "kw_regfile.h"
#include "spi_slave.h"

#define XQSPI_MODEL_CS   8u
#define XQSPI_MODEL_FIFO 32u
#define XQSPI_MODEL_SIZE 0x24u              /* bytes of the register block */

struct xqspi_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[9];
    uint32_t clock_hz;                  /* input clock */
    uint32_t lines, depth;              /* what this instance has: data lines, bytes in the FIFO */
    uint32_t irq;                       /* interrupt line + 1; 0: not wired */
    uint32_t req[2];                    /* the levels + 1 that the ONE request line drives, 0: none. Two for a DMA controller with
                                         * an input for each direction */
    struct spi_slave *slave[XQSPI_MODEL_CS];
    uint32_t closed;                    /* bit n: nobody may select line n now; whoever does is a violation */
    struct spi_slave *on;               /* the device of the running command */
    uint8_t fifo[XQSPI_MODEL_FIFO];
    uint32_t head, n;                   /* oldest byte in the FIFO, bytes in it */
    uint32_t to_wire, to_push;          /* data bytes of the command that are not on the wire yet, that DATA still wants (out) */
    uint64_t done_at;                   /* end of what is on the wire: the header or a byte */
    uint8_t running, busy, header;      /* a command runs; something is on the wire; it is the header */
    uint8_t shift, stuck, lost;         /* the byte that comes in; 1: nothing on the wire ends any more */
    uint8_t done, err;                  /* STATUS.DONE, STATUS.ERR */
    uint32_t lose;                      /* the n-th command from now does not reach the device, and never ends */
    /* Faults of the request line: [0] while data come in, [1] while they go out. */
    uint32_t stop_after[2];             /* the line stays low once the DMA controller has moved so many bytes; ~0 after the init */
    uint32_t served[2];                 /* bytes that the DMA controller has moved */
    uint32_t fail_at;                   /* the n-th access to DATA from now, by anybody, cannot be served: STATUS.ERR. 0: none */
    uint32_t errors;                    /* how often STATUS.ERR was set */
    uint32_t aborts;                    /* commands that ABORT has ended */
    uint32_t setups;                    /* writes of CLKDIV */
    uint32_t selects, bytes;            /* commands started, data bytes on the wire */
    uint64_t clocks;                    /* SCK periods */
    uint32_t trace;                     /* a hash over all that has been on the wire, as in xspi_model.h */
};
extern const struct kw_sim_model_ops xqspi_model_ops;
extern const struct kw_sim_model_desc xqspi_model_desc;
/* Power-on state. cfg->irq[0]: the interrupt line, 0 = not wired. cfg->param[0]: input clock in Hz; param[1]: data lines, 0 = 1;
 * param[2]: bytes in the FIFO, 0 = 16; param[4], param[5]: levels of the request line + 1, 0 = none; link[0], link[1]: struct
 * spi_slave * of the devices at chip select 0 and 1. */
void xqspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts a device at a chip select. */
void xqspi_model_attach(struct xqspi_model *m, uint32_t cs, struct spi_slave *s);
/* The FIFO could not serve an access, now: STATUS.ERR is set and the command ends as by ABORT. Also from a hook of the bus. */
void xqspi_model_error(struct xqspi_model *m);
/* Faults, as in xspi_model.h. */
void xqspi_model_kill(void *model);
void xqspi_model_freeze(void *model);

#endif /* XQSPI_MODEL_H */
