/* Chip models behind the controllers of the SPI test world, and one device of driver spi_nor whose configuration a test
 * changes at run time. */
#ifndef NOR_WORLD_H
#define NOR_WORLD_H

#include "devicetree_generated.h"
#include "flash/spi_nor.h"
#include "flash/spi_nor_parts.h"
#include <kw/drivers/flash.h>
#include <kw/dtcfg/spi_nor.h>
#include "nor_chip_model.h"
#include "spi_world.h"

#define NOR_ARRAY (16u << 20)
extern struct nor_chip nor_hw;              /* the chip at chip select 0 of all four controllers */
extern uint8_t nor_array[NOR_ARRAY];

/* The device: `nor`, with a configuration in RAM. */
extern struct spi_nor_cfg nor_conf;
extern struct spi_nor_data nor_priv;
extern struct kw_devstate nor_state_;
extern const struct kw_device nor;

/* A fresh world on the kernel stand-in: bus, controllers (probed), a new chip of this part with an erased array, and `nor`
 * on this controller with four lines, 50 MHz, permanent locks allowed and the part named if it shares its ID. */
void nor_world(const struct kw_device *bus, uint32_t part);
/* The same without erasing the array. */
void nor_world_keep(const struct kw_device *bus, uint32_t part);
/* Probes `nor` as the driver core does. Returns the result of the probe. */
int nor_start_(void);
/* Status write commands that the chip has decoded, volatile ones included. */
uint32_t nor_sr_commands(void);
/* 1 if nobody holds one of the buses. */
int nor_buses_free(void);

#endif /* NOR_WORLD_H */
