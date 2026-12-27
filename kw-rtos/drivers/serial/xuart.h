/* Driver xuart: registers and data of the MODEL UART "kw,placeholder-uart".
 *
 * The IP is invented. It exists only as the behavioural model tests/models/xuart_model.c, so that the serial class can be
 * built and tested before the real UART is known. All registers are 32 bits wide.
 * xuart 드라이버. 모의 UART "kw,placeholder-uart"의 레지스터와 데이터다. 가상 IP로 tests/models/xuart_model.c의 동작 모델에만
 * 존재한다. 실제 UART가 정해지기 전에도 직렬 클래스를 빌드하고 테스트하기 위해 만들었다. 모든 레지스터는 32비트다. */
#ifndef DRV_XUART_H
#define DRV_XUART_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define XUART_DATA          0x00u           /* read: takes the oldest received byte, only while RXNE is set. Write: puts a
                                             * byte into the transmit FIFO, only while TXNF is set
                                             * RXNE가 켜졌을 때만 읽어 가장 먼저 받은 바이트를 꺼낸다. TXNF가 켜졌을 때만 써서
                                             * 송신 FIFO에 한 바이트를 넣는다. */
#define XUART_DATA_BYTE         KW_MASK(7, 0)
#define XUART_DATA_FE           KW_BIT(8)   /* read only: framing error / 읽기 전용. 프레이밍 오류 */
#define XUART_DATA_PE           KW_BIT(9)   /* parity error / 패리티 오류 */
#define XUART_DATA_BRK          KW_BIT(10)  /* break / 브레이크 */
#define XUART_DATA_OE           KW_BIT(11)  /* a byte before this one was lost / 이 바이트 전에 한 바이트를 잃었다. */
#define XUART_STATUS        0x04u           /* read only / 읽기 전용 */
#define XUART_ST_RXNE           KW_BIT(0)   /* received data waiting / 받은 데이터가 대기 중이다. */
#define XUART_ST_TXNF           KW_BIT(1)   /* the transmit FIFO has room / 송신 FIFO에 자리가 있다. */
#define XUART_ST_TXIDLE         KW_BIT(2)   /* transmit FIFO and shift register are empty
                                             * 송신 FIFO와 시프트 레지스터가 비었다. */
#define XUART_CTRL          0x08u
#define XUART_CTRL_EN           KW_BIT(0)   /* 0: both FIFOs are emptied, the line is idle
                                             * 0이면 두 FIFO가 비워지고 선로가 유휴 상태가 된다. */
#define XUART_CTRL_RXIE         KW_BIT(1)   /* interrupt while RXNE / RXNE가 켜진 동안 인터럽트 발생 */
#define XUART_CTRL_TXIE         KW_BIT(2)   /* interrupt while TXNF / TXNF가 켜진 동안 인터럽트 발생 */
#define XUART_CTRL_PAREN        KW_BIT(3)
#define XUART_CTRL_PARODD       KW_BIT(4)
#define XUART_CTRL_STOP2        KW_BIT(5)
#define XUART_CTRL_FLOW         KW_BIT(6)   /* RTS / CTS / RTS / CTS 흐름 제어 */
#define XUART_CTRL_BITS         KW_MASK(9, 8)   /* data bits - 5 / 데이터 비트 수 - 5 */
#define XUART_BAUDDIV       0x0Cu
#define XUART_BAUDDIV_MAX       0xFFFFFu    /* bits 19:0: input clock / baud, 1 or more
                                             * 비트 19:0은 입력 클록 / baud이며 1 이상이다. */

struct xuart_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data
                                             * 첫 멤버라 클래스 코어가 dev->data에서 찾는다. */
    uint8_t on;                             /* the clock is on / 클록이 켜져 있다. */
};

#endif /* DRV_XUART_H / DRV_XUART_H 헤더 가드 */
