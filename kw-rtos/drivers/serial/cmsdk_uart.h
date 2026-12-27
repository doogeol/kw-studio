/* Driver cmsdk_uart: registers and data of the APB UART of Arm's Cortex-M System Design Kit (cmsdk_apb_uart), as in
 * Arm DDI 0479D, 4.3, table 4-7. All registers are 32 bits wide.
 * cmsdk_uart 드라이버. Arm DDI 0479D의 4.3절 표 4-7에 따른 Arm Cortex-M System Design Kit의 APB UART(cmsdk_apb_uart)
 * 레지스터와 데이터다. 모든 레지스터는 32비트다. */
#ifndef DRV_CMSDK_UART_H
#define DRV_CMSDK_UART_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define CMSDK_UART_DATA         0x00u       /* read: the received byte, which empties the receive buffer. Write: a byte for
                                             * the transmit buffer. Each buffer holds one byte beside the shift register
                                             * 읽으면 수신 바이트를 가져오면서 수신 버퍼가 빈다. 쓰면 송신 버퍼에 한 바이트를
                                             * 넣는다. 각 버퍼는 시프트 레지스터 외에 한 바이트를 보관한다. */
#define CMSDK_UART_STATE        0x04u
#define CMSDK_UART_ST_TXFULL        KW_BIT(0)   /* read only: the transmit buffer is full / 읽기 전용. 송신 버퍼가 찼다. */
#define CMSDK_UART_ST_RXFULL        KW_BIT(1)   /* read only: a received byte waits / 읽기 전용. 받은 바이트가 대기 중이다. */
#define CMSDK_UART_ST_TXOVR         KW_BIT(2)   /* a byte was written into the full buffer; write 1 to clear
                                                 * 이미 찬 버퍼에 한 바이트를 썼다. 1을 써서 지운다. */
#define CMSDK_UART_ST_RXOVR         KW_BIT(3)   /* a byte arrived while one was waiting; write 1 to clear
                                                 * 바이트가 대기 중일 때 새 바이트가 왔다. 1을 써서 지운다. */
#define CMSDK_UART_CTRL         0x08u
#define CMSDK_UART_CTRL_TXEN        KW_BIT(0)
#define CMSDK_UART_CTRL_RXEN        KW_BIT(1)
#define CMSDK_UART_CTRL_TXIE        KW_BIT(2)
#define CMSDK_UART_CTRL_RXIE        KW_BIT(3)
#define CMSDK_UART_INT          0x0Cu       /* INTSTATUS, INTCLEAR: read: requests; write 1 to clear
                                             * INTSTATUS, INTCLEAR는 읽으면 요청을 보여 주고 1을 쓰면 지운다. */
#define CMSDK_UART_INT_TX           KW_BIT(0)   /* the transmit buffer has become free: an event, not a state
                                                 * 송신 버퍼가 비는 순간의 이벤트다. 빈 상태 자체를 나타내지는 않는다. */
#define CMSDK_UART_INT_RX           KW_BIT(1)   /* a byte has arrived: likewise / 바이트가 도착한 순간도 마찬가지다. */
#define CMSDK_UART_INT_ALL          KW_MASK(3, 0)
#define CMSDK_UART_BAUDDIV      0x10u       /* clocks of the block per bit; to be written before the UART is enabled
                                             * 비트당 블록 클록 수. UART를 켜기 전에 쓴다. */
#define CMSDK_UART_BAUDDIV_MIN      16u
#define CMSDK_UART_BAUDDIV_MAX      0xFFFFFu

struct cmsdk_uart_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data
                                             * 첫 멤버라 클래스 코어가 dev->data에서 찾는다. */
    uint32_t written;                       /* tick of the last byte that went into the transmit buffer; under the port lock
                                             * 마지막 바이트를 송신 버퍼에 넣은 틱. 포트 락으로 보호한다. */
    uint8_t  owed;                          /* one handler run has served both requests: the other line comes in vain
                                             * 한 번의 핸들러 실행이 두 요청을 처리했으므로 다른 선에서는 와도 할 일이 없다. */
    uint8_t  on;                            /* the clock is on / 클록이 켜져 있다. */
};

#endif /* DRV_CMSDK_UART_H / DRV_CMSDK_UART_H 헤더 가드 */
