/* Driver xuart: registers and data of the MODEL UART "kw,placeholder-uart".
 *
 * The IP is invented. It exists only as the behavioural model tests/models/xuart_model.c, so that the serial class can be
 * built and tested before the real UART is known. All registers are 32 bits wide. */
#ifndef DRV_XUART_H
#define DRV_XUART_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define XUART_DATA          0x00u           /* read: takes the oldest received byte, only while RXNE is set. Write: puts a
                                             * byte into the transmit FIFO, only while TXNF is set */
#define XUART_DATA_BYTE         KW_MASK(7, 0)
#define XUART_DATA_FE           KW_BIT(8)   /* read only: framing error */
#define XUART_DATA_PE           KW_BIT(9)   /* parity error */
#define XUART_DATA_BRK          KW_BIT(10)  /* break */
#define XUART_DATA_OE           KW_BIT(11)  /* a byte before this one was lost */
#define XUART_STATUS        0x04u           /* read only */
#define XUART_ST_RXNE           KW_BIT(0)   /* received data waiting */
#define XUART_ST_TXNF           KW_BIT(1)   /* the transmit FIFO has room */
#define XUART_ST_TXIDLE         KW_BIT(2)   /* transmit FIFO and shift register are empty */
#define XUART_CTRL          0x08u
#define XUART_CTRL_EN           KW_BIT(0)   /* 0: both FIFOs are emptied, the line is idle */
#define XUART_CTRL_RXIE         KW_BIT(1)   /* interrupt while RXNE */
#define XUART_CTRL_TXIE         KW_BIT(2)   /* interrupt while TXNF */
#define XUART_CTRL_PAREN        KW_BIT(3)
#define XUART_CTRL_PARODD       KW_BIT(4)
#define XUART_CTRL_STOP2        KW_BIT(5)
#define XUART_CTRL_FLOW         KW_BIT(6)   /* RTS / CTS */
#define XUART_CTRL_BITS         KW_MASK(9, 8)   /* data bits - 5 */
#define XUART_BAUDDIV       0x0Cu
#define XUART_BAUDDIV_MAX       0xFFFFFu    /* bits 19:0: input clock / baud, 1 or more */

struct xuart_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data */
    uint8_t on;                             /* the clock is on */
};

#endif /* DRV_XUART_H */
