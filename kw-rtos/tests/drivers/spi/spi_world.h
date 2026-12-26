/* The controllers of spi.overlay.dts on the simulated bus. For the suites of class spi and of class flash. With
 * spi_dma.overlay.dts, spi_dma250.overlay.dts or spi_pl330.overlay.dts behind it also their DMA controller. */
#ifndef SPI_WORLD_H
#define SPI_WORLD_H

#include "devicetree_generated.h"
#include "xqspi_model.h"
#include "xspi_model.h"
#if KW_DT_CLASS_DMA > 0
#include <kw/drivers/spi_dma.h>
#endif

#define SPI_WORLD_HZ 100000000u                 /* clock of the controllers */
/* What the instance spi0 of the chip under test has. Another depth than 16 stands for a revision without CTRL.RXDIS. */
#ifndef SPI_WORLD_LINES
#define SPI_WORLD_LINES 4u
#endif
#ifndef SPI_WORLD_DEPTH
#define SPI_WORLD_DEPTH 16u
#endif
/* The DMA controller of the overlay: 80 (PL080), 250 (DMA-250) or 330 (DMA-330). */
#ifndef SPI_WORLD_DMA
#define SPI_WORLD_DMA 80
#endif
/* Mappings that the driver of the DMA controller keeps for itself: the DMA-330 has the programs of its channels in RAM. */
#define SPI_WORLD_MAPPED (SPI_WORLD_DMA == 330 ? 1u : 0u)
/* Bit i: controller i is an xqspi, not an xspi. spi_q0, spi_q1 and spi_q3.overlay.dts say so in the devicetree. */
#ifndef SPI_WORLD_Q
#define SPI_WORLD_Q 0u
#endif
#define SPI_WORLD_IS_Q(i) ((SPI_WORLD_Q >> (i) & 1u) != 0u)

extern struct xspi_model spi_hw[4];             /* spi0 to spi3; those of SPI_WORLD_Q are idle, their models are in spi_q[] */
extern struct xqspi_model spi_q[4];
/* The model of spi0 and of spi3, whichever it is: what both have carries the same names. */
#if SPI_WORLD_Q & 1
#define spi_hw0 spi_q[0]
#else
#define spi_hw0 spi_hw[0]
#endif
#if SPI_WORLD_Q & 8
#define spi_hw3 spi_q[3]
#else
#define spi_hw3 spi_hw[3]
#endif
/* Maps the four models, in power-on state, with nothing behind the chip selects, and the DMA controller. Behind
 * kw_sim_bus_reset(), with no device in use. env: what the models of the SPI controllers see. */
void spi_world_map(const struct kw_sim_env *env);
/* Puts a device at a chip select of controller i. NULL: none. */
void spi_world_attach(uint32_t i, uint32_t cs, struct spi_slave *s);
/* From now on every selection of a line of controller i that has its bit in `lines` is a violation of the bus. 0: none is. */
void spi_world_close(uint32_t i, uint32_t lines);
/* Power of spi0 is gone, or nothing changes in it any more. Hooks for kw_sim_at_access(); arg is not used. */
void spi_world_kill0(void *arg);
void spi_world_freeze0(void *arg);
/* The driver of controller i forgets everything: before its next first probe. */
void spi_world_forget(uint32_t i);

#if KW_DT_CLASS_DMA > 0
/* What the driver of controller i keeps about its DMA. */
struct kw_spi_dma *spi_world_dma(uint32_t i);
/* The driver of the DMA controller forgets who has claimed its channels: before its next first probe. */
void spi_world_unclaim(void);
/* One access of the DMA controller ends with a bus error: the n-th one from now on (n >= 1) of this kind. 0: none. */
enum spi_world_access { SPI_DMA_RX_REG, SPI_DMA_RX_MEM, SPI_DMA_TX_MEM, SPI_DMA_TX_REG, SPI_DMA_ACCESSES };
void spi_world_fail(enum spi_world_access kind, uint32_t n);
/* Accesses of each kind since spi_world_map(). */
extern uint32_t spi_world_count[SPI_DMA_ACCESSES];
/* Channels that have been switched on since spi_world_map(). */
extern uint32_t spi_world_starts;
/* From now on the DMA controller confirms no stop of a channel. */
void spi_world_no_stop(void);
/* It does again, also a stop that has been asked for before. */
void spi_world_stop_again(void);
/* From this time on (microseconds of the bus) the request lines of spi0 have no fault (stop_after, hold). ~0: never. */
extern uint64_t spi_world_repair_at;
/* The largest burst that the drivers may use with a threshold of `depth` / 2. */
uint32_t spi_world_burst(uint32_t depth);
#endif

#endif /* SPI_WORLD_H */
