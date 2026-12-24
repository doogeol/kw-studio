/* TEMPORARY stand-in for the header of driver spi_nor: its data type, with an invented size. */
#ifndef DRV_SPI_NOR_H
#define DRV_SPI_NOR_H

#include <stdint.h>

struct spi_nor_data {
    uint32_t state[2];
};

#endif /* DRV_SPI_NOR_H */
