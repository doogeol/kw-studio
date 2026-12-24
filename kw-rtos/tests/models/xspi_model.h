/* Behavioural model of the MODEL SPI controller "kw,placeholder-spi". It describes no real hardware: its registers are those
 * of doc/spi-flash.md, invented for the simulation. */
#ifndef XSPI_MODEL_H
#define XSPI_MODEL_H

#include "kw_regfile.h"
#include "spi_slave.h"

#define XSPI_MODEL_CS 8u

struct xspi_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[4];
    uint32_t clock_hz;                  /* input clock */
    uint32_t lines;                     /* data lines of this instance */
    struct spi_slave *slave[XSPI_MODEL_CS];
    uint64_t done_at;                   /* end of the byte on the wire */
    uint8_t busy, rx, stuck, lost;
    uint32_t lose;                      /* the n-th chip-select cycle from now does not reach the device, and no byte of it ends */
    uint32_t setups;                    /* writes of CLKDIV */
    uint32_t selects, bytes;            /* chip-select cycles, bytes on the wire */
    uint64_t clocks;                    /* SCK periods */
};
extern const struct kw_sim_model_ops xspi_model_ops;
extern const struct kw_sim_model_desc xspi_model_desc;
/* Power-on state. cfg->param[0]: input clock in Hz; param[1]: data lines, 0 = 1; link[0], link[1]: struct spi_slave * of the
 * devices at chip select 0 and 1. */
void xspi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts a device at a chip select. */
void xspi_model_attach(struct xspi_model *m, uint32_t cs, struct spi_slave *s);
/* Faults. kill: power is gone, reads give all ones; freeze: nothing changes any more. Both also from a hook of the bus. The
 * member stuck = 1: no byte ends any more. */
void xspi_model_kill(void *model);
void xspi_model_freeze(void *model);

#endif /* XSPI_MODEL_H */
