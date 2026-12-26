/* A judge between the driver of an SPI NOR flash and the controller: it sees the address of a memory command with all its 32
 * bits, before the controller drops those that do not fit into three address bytes. The model of the chip sees only the rest,
 * and that is a valid address.
 *
 * A test compiles the driver itself, with
 *     #include "spi_mem_tap.h"
 *     #define kw_spi_mem_owner spi_mem_tap_owner
 *     #include "../../../drivers/flash/spi_nor.c"
 *     #undef kw_spi_mem_owner */
#ifndef SPI_MEM_TAP_H
#define SPI_MEM_TAP_H

#include <stdint.h>
#include "spi/spi_owner.h"

/* True size of the chip in bytes, not what the driver believes; 0: judges nothing. */
extern uint32_t spi_mem_tap_size;
/* Commands so far; those that carry an address. */
extern uint32_t spi_mem_tap_commands, spi_mem_tap_addressed;
/* kw_spi_mem_owner() behind the judge. A violation: an address, or the extent of the command, behind the end of the chip; an
 * erase whose address is not on its unit; an address with bits that its address bytes do not carry. */
int spi_mem_tap_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

#endif /* SPI_MEM_TAP_H */
