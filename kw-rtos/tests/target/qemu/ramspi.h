/* TEST: an SPI controller for machines that have none. Line 0 is a flash chip of 4 MiB that says EFh 40h 16h and holds a pattern, line 1
 * a device that answers every command with 5Ah. */
#ifndef RAMSPI_H
#define RAMSPI_H

#include <kw/drivers/spi.h>

struct ramspi_data {
    struct kw_spi_bus bus;                  /* first: the class part */
    uint32_t ctrl;                          /* the "register": number of the line in bits 8 to 10 */
    volatile uint32_t selects[2];           /* commands that have reached each line */
    volatile uint32_t changes;              /* those to the flash that would change it */
    void (*volatile inside)(void);          /* called in the data phase of the next command to the flash, once */
};
#define RAMSPI_CS KW_MASK(10, 8)

/* Byte `at` of the flash. */
static inline uint8_t ramspi_byte(uint32_t at) { return (uint8_t)(at * 3u + (at >> 8)); }

#endif /* RAMSPI_H */
