/* Driver of the MODEL SPI controller "kw,placeholder-spi": registers and data.
 *
 * THE REGISTERS DESCRIBE NO REAL CHIP. They are invented for the simulation and stand for the common kind of controller: a
 * shift register between a transmit and a receive FIFO, chip select under software control, two request lines to a DMA
 * controller, no interrupt line. A driver for a real controller of this kind keeps the structure of xspi.c and replaces the
 * registers. */
#ifndef DRV_XSPI_H
#define DRV_XSPI_H

#include <kw/drivers/spi.h>
#include <kw/dtcfg/xspi.h>
#include <kw/reg.h>

#ifndef XSPI_ANY_DMA                        /* comes with the devicetree of an image; a loadable driver works without DMA */
#define XSPI_ANY_DMA 0
#endif
#if XSPI_ANY_DMA
#include <kw/drivers/spi_dma.h>
#endif

#define XSPI_CTRL           0x00u           /* RW. The bits below LINES change only while CSON is 0, LINES to RXDIS only while
                                             * BUSY is 0 */
#define XSPI_CTRL_EN            KW_BIT(0)   /* 0: the FIFOs are emptied, the shift register stops, the request lines are low */
#define XSPI_CTRL_CPHA          KW_BIT(1)
#define XSPI_CTRL_CPOL          KW_BIT(2)
#define XSPI_CTRL_LSBF          KW_BIT(3)   /* lowest bit first; one line only */
#define XSPI_CTRL_CSHIGH        KW_BIT(4)   /* the line that CS names is active high; the others stay as they are */
#define XSPI_CTRL_CS            KW_MASK(10, 8)      /* number of the chip select line */
#define XSPI_CTRL_LINES         KW_MASK(13, 12)     /* data lines: 0 one (out and in at the same time), 1 two, 2 four (one way) */
#define XSPI_CTRL_DIROUT        KW_BIT(14)  /* with two or four lines. 1: they carry what is sent, nothing is received. 0: they are
                                             * sampled, and a byte written to DATA only makes the clocks for one byte */
#define XSPI_CTRL_RXDIS         KW_BIT(15)  /* received bytes are dropped; only with CAPS.RXDIS */
#define XSPI_CTRL_CSON          KW_BIT(16)  /* the chip select is asserted while this is 1 */
#define XSPI_CLKDIV         0x04u           /* RW [15:0]: clock rate = input clock / (2 x (CLKDIV + 1)) */
#define XSPI_DATA           0x08u           /* accesses of 32 bits, or of one byte. Write: to the transmit FIFO, which must not be
                                             * full; read: from the receive FIFO, which must not be empty */
#define XSPI_STATUS         0x0Cu           /* RO but for RXOVR */
#define XSPI_STATUS_BUSY        KW_BIT(0)   /* a byte is on the wire or in the transmit FIFO */
#define XSPI_STATUS_RXVALID     KW_BIT(1)   /* the receive FIFO is not empty */
#define XSPI_STATUS_TXNF        KW_BIT(2)   /* the transmit FIFO is not full */
#define XSPI_STATUS_RXOVR       KW_BIT(3)   /* W1C: a byte came in with the receive FIFO full and is lost */
#define XSPI_STATUS_RXLVL       KW_MASK(13, 8)      /* bytes in the receive FIFO */
#define XSPI_STATUS_TXLVL       KW_MASK(21, 16)     /* bytes in the transmit FIFO */
#define XSPI_FIFOCFG        0x10u           /* RW. One write may set thresholds and enables. They act on the request lines only */
#define XSPI_FIFOCFG_RXTHR      KW_MASK(5, 0)       /* the receive request rises with so many bytes in the FIFO */
#define XSPI_FIFOCFG_TXTHR      KW_MASK(13, 8)      /* the transmit request rises with room for so many */
#define XSPI_FIFOCFG_RXDMAEN    KW_BIT(16)
#define XSPI_FIFOCFG_TXDMAEN    KW_BIT(17)
#define XSPI_CAPS           0x14u           /* RO: what this instance has */
#define XSPI_CAPS_DEPTH         KW_MASK(7, 0)       /* bytes in each FIFO: 4 to 32 */
/* [15:8] of CAPS as in xspi_data.caps. */
#define XSPI_CAPS_LINES         0x3u        /* the most data lines, as in CTRL.LINES */
#define XSPI_CAPS_RXDIS         0x4u        /* CTRL.RXDIS exists */

struct xspi_data {
    struct kw_spi_bus bus;                  /* first: the class part */
#if XSPI_ANY_DMA
    struct kw_spi_dma dma;
#endif
    uint32_t ctrl;                          /* CTRL for the configuration in force, chip select released */
    uint32_t byte_us;                       /* longest time of one byte at the rate in force: 100 us and twice its own */
    uint8_t depth;                          /* bytes in each FIFO */
    uint8_t caps;                           /* XSPI_CAPS_LINES, XSPI_CAPS_RXDIS */
    uint8_t on;                             /* the clock of the controller is on */
};

#endif /* DRV_XSPI_H */
