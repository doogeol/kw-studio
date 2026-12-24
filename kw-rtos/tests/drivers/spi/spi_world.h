/* The controllers of spi.overlay.dts on the simulated bus. For the suites of class spi and of class flash. */
#ifndef SPI_WORLD_H
#define SPI_WORLD_H

#include "xspi_model.h"

#define SPI_WORLD_HZ 100000000u                 /* clock of the controllers */
extern struct xspi_model spi_hw[4];             /* spi0 to spi3 */
/* Maps the four models, in power-on state, with nothing behind the chip selects. Behind kw_sim_bus_reset(). env: what the
 * models see. */
void spi_world_map(const struct kw_sim_env *env);

#endif /* SPI_WORLD_H */
