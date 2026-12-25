/* Driver of the MODEL SPI controller "kw,placeholder-qspi": registers and data.
 *
 * THE REGISTERS DESCRIBE NO REAL CHIP. They are invented for the simulation and stand for the other common kind of
 * controller: a whole command of a memory chip in registers (opcode, address, dummy clocks, length), one data FIFO, one
 * request line to a DMA controller, one interrupt line. It runs memory commands only. A driver for a real controller of this
 * kind keeps the structure of xqspi.c and replaces the registers. */
#ifndef DRV_XQSPI_H
#define DRV_XQSPI_H

#include <kw/drivers/spi.h>
#include <kw/dtcfg/xqspi.h>
#include <kw/reg.h>

#ifndef XQSPI_ANY_DMA                       /* comes with the devicetree of an image; a loadable driver works without DMA */
#define XQSPI_ANY_DMA 0
#endif
#if XQSPI_ANY_DMA
#include <kw/drivers/spi_dma.h>
#endif

#define XQSPI_CTRL          0x00u           /* RW. Everything but the two interrupt enables changes only while BUSY is 0 */
#define XQSPI_CTRL_EN           KW_BIT(0)
#define XQSPI_CTRL_MODE3        KW_BIT(1)   /* 1: SPI mode 3, 0: mode 0 */
#define XQSPI_CTRL_DONEIE       KW_BIT(4)   /* interrupt while STATUS.DONE */
#define XQSPI_CTRL_ERRIE        KW_BIT(5)   /* interrupt while STATUS.ERR */
#define XQSPI_CTRL_CS           KW_MASK(10, 8)      /* chip select of the next command; the hardware asserts it, active low */
#define XQSPI_CLKDIV        0x04u           /* RW [15:0]: clock rate = input clock / (2 x (CLKDIV + 1)) */
#define XQSPI_CMD           0x08u           /* RW. Written while BUSY is 0, but for ABORT */
#define XQSPI_CMD_OPCODE        KW_MASK(7, 0)       /* always on one line */
#define XQSPI_CMD_ADDRLEN       KW_MASK(9, 8)       /* 0 no address, 1 three bytes, 2 four */
#define XQSPI_CMD_ALINES        KW_MASK(11, 10)     /* lines of address and dummy clocks: 0 one, 1 two, 2 four */
#define XQSPI_CMD_DLINES        KW_MASK(13, 12)     /* lines of the data, the same way */
#define XQSPI_CMD_DIROUT        KW_BIT(14)  /* 1: the data go to the chip */
#define XQSPI_CMD_DUMMY         KW_MASK(20, 16)     /* clocks. The address lines are high during the first two, then released */
#define XQSPI_CMD_ABORT         KW_BIT(30)  /* written alone: a command ends at once, without DONE; the chip select is released
                                             * and the FIFO is emptied */
#define XQSPI_CMD_GO            KW_BIT(31)  /* starts: select, opcode, address, dummy clocks, LEN data bytes, release */
#define XQSPI_ADDR          0x0Cu           /* RW, while BUSY is 0. Most significant byte first on the wire */
#define XQSPI_LEN           0x10u           /* RW, while BUSY is 0. Data bytes; 0: no data phase */
#define XQSPI_DATA          0x14u           /* the FIFO; accesses of 32 bits, or of one byte. Read: from the chip; write: to it.
                                             * The clock pauses while the FIFO is full (in) or empty (out) */
#define XQSPI_STATUS        0x18u
#define XQSPI_STATUS_BUSY       KW_BIT(0)   /* a command is on the wire */
#define XQSPI_STATUS_DONE       KW_BIT(1)   /* W1C: the command has ended on the wire */
#define XQSPI_STATUS_ERR        KW_BIT(2)   /* W1C: DATA read while empty or written while full, by the CPU or by DMA. The command
                                             * has ended as by ABORT */
#define XQSPI_STATUS_RXNE       KW_BIT(3)   /* the FIFO is not empty */
#define XQSPI_STATUS_TXNF       KW_BIT(4)   /* the FIFO is not full */
#define XQSPI_STATUS_LVL        KW_MASK(13, 8)      /* bytes in the FIFO */
#define XQSPI_FIFOCFG       0x1Cu           /* RW */
#define XQSPI_FIFOCFG_THR       KW_MASK(5, 0)       /* the request rises with so many bytes in the FIFO (in), or with room for so many
                                             * while the command runs and wants bytes (out) */
#define XQSPI_FIFOCFG_DMAEN     KW_BIT(16)
#define XQSPI_CAPS          0x20u           /* RO: what this instance has */
#define XQSPI_CAPS_DEPTH        KW_MASK(7, 0)       /* bytes in the FIFO: 4 to 32 */
#define XQSPI_CAPS_LINES        KW_MASK(9, 8)       /* the most data lines, as in CMD.DLINES */

struct xqspi_data {
    struct kw_spi_bus bus;                  /* first: the class part */
#if XQSPI_ANY_DMA
    struct kw_spi_dma dma;
    kw_drv_spin_t lock;                     /* the handler against the end of a failed command and against suspend: CTRL,
                                             * STATUS.ERR, the wake-up and `on` */
#endif
    uint32_t ctrl;                          /* CTRL for the configuration in force */
    uint32_t byte_us;                       /* longest time of one byte at the rate in force: 100 us and twice its own */
    uint8_t depth;                          /* bytes in the FIFO */
    uint8_t lines;                          /* CAPS.LINES */
    uint8_t on;                             /* the clock of the controller is on */
};

#endif /* DRV_XQSPI_H */
