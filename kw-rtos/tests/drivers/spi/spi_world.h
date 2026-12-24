/* The controllers of spi.overlay.dts on the simulated bus. For the suites of class spi and of class flash. With
 * spi_dma.overlay.dts behind it also their DMA controller. */
#ifndef SPI_WORLD_H
#define SPI_WORLD_H

#include "devicetree_generated.h"
#include "xspi_model.h"
#if KW_DT_CLASS_DMA > 0
#include "pl080_model.h"
#endif

#define SPI_WORLD_HZ 100000000u                 /* clock of the controllers */
/* What the instance spi0 of the chip under test has. Another depth than 16 stands for a revision without CTRL.RXDIS. */
#ifndef SPI_WORLD_LINES
#define SPI_WORLD_LINES 4u
#endif
#ifndef SPI_WORLD_DEPTH
#define SPI_WORLD_DEPTH 16u
#endif
extern struct xspi_model spi_hw[4];             /* spi0 to spi3 */
/* Maps the four models, in power-on state, with nothing behind the chip selects, and the DMA controller. Behind
 * kw_sim_bus_reset(), with no device in use. env: what the models of the SPI controllers see. */
void spi_world_map(const struct kw_sim_env *env);

#if KW_DT_CLASS_DMA > 0
extern struct pl080_model spi_dma_hw;
/* The driver of the DMA controller forgets who has claimed its channels: before its next first probe. */
void spi_world_unclaim(void);
/* One access of the DMA controller ends with a bus error: the n-th one from now on (n >= 1) of this kind. 0: none. */
enum spi_world_access { SPI_DMA_RX_REG, SPI_DMA_RX_MEM, SPI_DMA_TX_MEM, SPI_DMA_TX_REG, SPI_DMA_ACCESSES };
void spi_world_fail(enum spi_world_access kind, uint32_t n);
/* Accesses of each kind since spi_world_map(). */
extern uint32_t spi_world_count[SPI_DMA_ACCESSES];
/* From this time on (microseconds of the bus) the request lines of spi0 have no fault (stop_after, hold). ~0: never. */
extern uint64_t spi_world_repair_at;
#endif

#endif /* SPI_WORLD_H */
