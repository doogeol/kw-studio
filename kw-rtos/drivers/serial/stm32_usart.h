/* Driver stm32_usart: registers and data of the USART of the STM32F2 (ST RM0033, chapter "Universal synchronous asynchronous
 * receiver transmitter"). The registers are 32 bits apart; the upper halves are reserved.
 * stm32_usart 드라이버의 STM32F2 USART 레지스터와 데이터다(ST RM0033의 "Universal synchronous asynchronous receiver
 * transmitter" 장). 레지스터 간격은 32비트이고 상위 절반은 예약 영역이다. */
#ifndef DRV_STM32_USART_H
#define DRV_STM32_USART_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define STM32_USART_SR          0x00u       /* PE to ORE go off by a read of SR with the bit set and a read of DR behind it
                                             * PE부터 ORE까지는 해당 비트가 설정된 상태에서 SR을 읽고 이어서 DR을 읽으면
                                             * 지워진다. */
#define STM32_USART_SR_PE           KW_BIT(0)   /* parity error of the byte in DR / DR에 있는 바이트의 패리티 오류 */
#define STM32_USART_SR_FE           KW_BIT(1)   /* framing error, or a break / 프레이밍 오류 또는 브레이크 */
#define STM32_USART_SR_NE           KW_BIT(2)   /* noise: the byte may be right / 잡음이 있어도 수신 바이트는 맞을 수 있다. */
#define STM32_USART_SR_ORE          KW_BIT(3)   /* a byte was lost BEHIND the one in DR
                                                 * DR에 있는 바이트 뒤에 온 한 바이트가 유실됐다. */
#define STM32_USART_SR_RXNE         KW_BIT(5)   /* a received byte waits in DR / 수신한 바이트가 DR에서 대기 중이다. */
#define STM32_USART_SR_TC           KW_BIT(6)   /* DR and the shift register are empty. Off by a read of SR and a write of DR
                                                 * DR과 시프트 레지스터가 모두 비었다. SR을 읽고 DR에 쓰면 지워진다. */
#define STM32_USART_SR_TXE          KW_BIT(7)   /* DR takes a byte to send / DR에 송신할 바이트를 쓸 수 있다. */
#define STM32_USART_DR          0x04u       /* read: the received byte, with its parity bit. Write: a byte to send
                                             * 읽으면 패리티 비트를 포함한 수신 바이트를 얻는다. 쓸 때는 송신할 바이트를
                                             * 넣는다. */
#define STM32_USART_BRR         0x08u       /* clocks of the block per bit, with 16 samples a bit (OVER8 = 0)
                                             * 비트당 블록 클록 수. 한 비트를 16회 샘플링한다(OVER8 = 0). */
#define STM32_USART_BRR_MIN         16u
#define STM32_USART_BRR_MAX         0xFFFFu
#define STM32_USART_CR1         0x0Cu
#define STM32_USART_CR1_RE          KW_BIT(2)
#define STM32_USART_CR1_TE          KW_BIT(3)
#define STM32_USART_CR1_RXNEIE      KW_BIT(5)   /* request while RXNE or ORE is set
                                                 * RXNE 또는 ORE가 설정된 동안 인터럽트를 요청한다. */
#define STM32_USART_CR1_TXEIE       KW_BIT(7)   /* request while TXE is set / TXE가 설정된 동안 인터럽트를 요청한다. */
#define STM32_USART_CR1_PS          KW_BIT(9)   /* 1: odd / 1이면 홀수 패리티 */
#define STM32_USART_CR1_PCE         KW_BIT(10)
#define STM32_USART_CR1_M           KW_BIT(12)  /* 1: 9 bits, of which the last is the parity bit if PCE is set
                                                 * 1이면 9비트다. PCE가 설정돼 있으면 마지막 비트가 패리티 비트다. */
#define STM32_USART_CR1_UE          KW_BIT(13)
#define STM32_USART_CR2         0x10u
#define STM32_USART_CR2_STOP_2      (2u << 12)  /* two stop bits / 정지 비트 2개 */
#define STM32_USART_CR3         0x14u       /* flow control, DMA, half duplex: 0, nothing of it
                                             * 0으로 두어 흐름 제어, DMA, 반이중 통신을 모두 끈다. */

struct stm32_usart_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data
                                             * 첫 멤버라 클래스 코어가 dev->data에서 찾는다. */
    uint8_t lost;                           /* an overrun that no byte has reported yet; under the port lock
                                             * 아직 수신 바이트와 함께 보고하지 않은 오버런. 포트 락으로 보호한다. */
    uint8_t on;                             /* the clock is on / 클록이 켜져 있다. */
};

#endif /* DRV_STM32_USART_H */
