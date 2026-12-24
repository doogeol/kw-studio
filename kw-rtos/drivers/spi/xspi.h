/* Driver of the MODEL SPI controller "kw,placeholder-spi": registers and data.
 *
 * THE REGISTERS DESCRIBE NO REAL CHIP. They are invented for the simulation and stand for the common kind of controller: a
 * shift register for one byte, chip select under software control, polled. A driver for a real controller of this kind
 * keeps the structure of xspi.c and replaces the registers. */
#ifndef DRV_XSPI_H
#define DRV_XSPI_H

#include <kw/drivers/spi.h>
#include <kw/reg.h>

#define XSPI_CTRL           0x00u           /* RW. Everything but CSON, LINES and IN changes only while CSON is 0 */
#define XSPI_CTRL_EN            KW_BIT(0)
#define XSPI_CTRL_CPHA          KW_BIT(1)
#define XSPI_CTRL_CPOL          KW_BIT(2)
#define XSPI_CTRL_LSBF          KW_BIT(3)   /* lowest bit first; one line only */
#define XSPI_CTRL_CSHIGH        KW_BIT(4)   /* chip select active high */
#define XSPI_CTRL_CS            KW_MASK(10, 8)      /* number of the chip select line */
#define XSPI_CTRL_LINES         KW_MASK(13, 12)     /* data lines of the next byte: 0 one (out and in), 1 two, 2 four */
#define XSPI_CTRL_IN            KW_BIT(14)  /* with two or four lines: 1 receives, 0 sends */
#define XSPI_CTRL_CSON          KW_BIT(16)  /* the chip select is asserted while this is 1 */
#define XSPI_CLKDIV         0x04u           /* RW [15:0]: clock rate = input clock / (2 x (CLKDIV + 1)) */
#define XSPI_DATA           0x08u           /* write: starts the exchange of one byte; read: the byte received */
#define XSPI_STATUS         0x0Cu           /* RO */
#define XSPI_STATUS_BUSY        KW_BIT(0)
#define XSPI_STATUS_RXVALID     KW_BIT(1)   /* the byte is exchanged; cleared by reading DATA. Set for sent bytes, too */

struct xspi_data {
    struct kw_spi_bus bus;                  /* first: the class part */
    uint32_t ctrl;                          /* CTRL for the configuration in force, chip select released */
    uint32_t byte_us;                       /* longest time of one byte at the rate in force */
    uint8_t on;                             /* the clock of the controller is on */
};

#endif /* DRV_XSPI_H */
