/* Driver cmsdk_uart: registers and data of the APB UART of Arm's Cortex-M System Design Kit (cmsdk_apb_uart), as in
 * Arm DDI 0479D, 4.3, table 4-7. All registers are 32 bits wide. */
#ifndef DRV_CMSDK_UART_H
#define DRV_CMSDK_UART_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define CMSDK_UART_DATA         0x00u       /* read: the received byte, which empties the receive buffer. Write: a byte for
                                             * the transmit buffer. Each buffer holds one byte beside the shift register */
#define CMSDK_UART_STATE        0x04u
#define CMSDK_UART_ST_TXFULL        KW_BIT(0)   /* read only: the transmit buffer is full */
#define CMSDK_UART_ST_RXFULL        KW_BIT(1)   /* read only: a received byte waits */
#define CMSDK_UART_ST_TXOVR         KW_BIT(2)   /* a byte was written into the full buffer; write 1 to clear */
#define CMSDK_UART_ST_RXOVR         KW_BIT(3)   /* a byte arrived while one was waiting; write 1 to clear */
#define CMSDK_UART_CTRL         0x08u
#define CMSDK_UART_CTRL_TXEN        KW_BIT(0)
#define CMSDK_UART_CTRL_RXEN        KW_BIT(1)
#define CMSDK_UART_CTRL_TXIE        KW_BIT(2)
#define CMSDK_UART_CTRL_RXIE        KW_BIT(3)
#define CMSDK_UART_INT          0x0Cu       /* INTSTATUS, INTCLEAR: read: requests; write 1 to clear */
#define CMSDK_UART_INT_TX           KW_BIT(0)   /* the transmit buffer has become free: an event, not a state */
#define CMSDK_UART_INT_RX           KW_BIT(1)   /* a byte has arrived: likewise */
#define CMSDK_UART_INT_ALL          KW_MASK(3, 0)
#define CMSDK_UART_BAUDDIV      0x10u       /* clocks of the block per bit; to be written before the UART is enabled */
#define CMSDK_UART_BAUDDIV_MIN      16u
#define CMSDK_UART_BAUDDIV_MAX      0xFFFFFu

struct cmsdk_uart_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data */
    uint32_t written;                       /* tick of the last byte that went into the transmit buffer; under the port lock */
    uint8_t  owed;                          /* one handler run has served both requests: the other line comes in vain */
    uint8_t  on;                            /* the clock is on */
};

#endif /* DRV_CMSDK_UART_H */
