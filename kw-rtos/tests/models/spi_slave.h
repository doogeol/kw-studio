/* The pins of an SPI bus between two models: a controller calls the device behind a chip select. */
#ifndef SPI_SLAVE_H
#define SPI_SLAVE_H

#include <stdint.h>

/* A device: the FIRST member of its model, so that a pointer to the model can be a link of the controller model. */
struct spi_slave {
    /* on = 1: selected, with the mode (KW_SPI_*) and the clock rate that hold until it is released (on = 0). */
    void (*select)(struct spi_slave *s, int on, uint32_t mode, uint32_t hz);
    /* One clock. out: levels of IO0 to IO3 that the controller drives, for the lines in the mask driven. Returns the levels
     * that the controller sees on all four; a line that nobody drives is high. */
    uint32_t (*clock)(struct spi_slave *s, uint32_t out, uint32_t driven);
};

#endif /* SPI_SLAVE_H */
