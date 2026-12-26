/* A device of an SPI bus that is no flash and has no driver: for tests of the bus itself. It answers every chip-select cycle with
 * the same bytes, on one line, highest bit first, and records what it gets. */
#ifndef SPI_PLAIN_MODEL_H
#define SPI_PLAIN_MODEL_H

#include "spi_slave.h"

struct spi_plain {
    struct spi_slave pins;              /* first: a pointer to the model is a link of the controller model */
    uint8_t answer[8];                  /* byte n of a cycle, the last one for all that follow */
    uint32_t selects;                   /* chip-select cycles */
    uint32_t bytes;                     /* whole bytes of the last one */
    uint32_t bits;                      /* of the byte that is on the wire */
    uint8_t in[32];                     /* the first bytes that it got in the last one */
};
/* Behind the chip select from now on: answers with the 8 bytes at `answer`. */
void spi_plain_init(struct spi_plain *p, const uint8_t *answer);

#endif /* SPI_PLAIN_MODEL_H */
