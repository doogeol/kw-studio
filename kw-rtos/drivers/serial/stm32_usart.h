/* Driver stm32_usart: registers and data of the USART of the STM32F2 (ST RM0033, chapter "Universal synchronous asynchronous
 * receiver transmitter"). The registers are 32 bits apart; the upper halves are reserved. */
#ifndef DRV_STM32_USART_H
#define DRV_STM32_USART_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define STM32_USART_SR          0x00u       /* PE to ORE go off by a read of SR with the bit set and a read of DR behind it */
#define STM32_USART_SR_PE           KW_BIT(0)   /* parity error of the byte in DR */
#define STM32_USART_SR_FE           KW_BIT(1)   /* framing error, or a break */
#define STM32_USART_SR_NE           KW_BIT(2)   /* noise: the byte may be right */
#define STM32_USART_SR_ORE          KW_BIT(3)   /* a byte was lost BEHIND the one in DR */
#define STM32_USART_SR_RXNE         KW_BIT(5)   /* a received byte waits in DR */
#define STM32_USART_SR_TC           KW_BIT(6)   /* DR and the shift register are empty. Off by a read of SR and a write of DR */
#define STM32_USART_SR_TXE          KW_BIT(7)   /* DR takes a byte to send */
#define STM32_USART_DR          0x04u       /* read: the received byte, with its parity bit. Write: a byte to send */
#define STM32_USART_BRR         0x08u       /* clocks of the block per bit, with 16 samples a bit (OVER8 = 0) */
#define STM32_USART_BRR_MIN         16u
#define STM32_USART_BRR_MAX         0xFFFFu
#define STM32_USART_CR1         0x0Cu
#define STM32_USART_CR1_RE          KW_BIT(2)
#define STM32_USART_CR1_TE          KW_BIT(3)
#define STM32_USART_CR1_RXNEIE      KW_BIT(5)   /* request while RXNE or ORE is set */
#define STM32_USART_CR1_TXEIE       KW_BIT(7)   /* request while TXE is set */
#define STM32_USART_CR1_PS          KW_BIT(9)   /* 1: odd */
#define STM32_USART_CR1_PCE         KW_BIT(10)
#define STM32_USART_CR1_M           KW_BIT(12)  /* 1: 9 bits, of which the last is the parity bit if PCE is set */
#define STM32_USART_CR1_UE          KW_BIT(13)
#define STM32_USART_CR2         0x10u
#define STM32_USART_CR2_STOP_2      (2u << 12)  /* two stop bits */
#define STM32_USART_CR3         0x14u       /* flow control, DMA, half duplex: 0, nothing of it */

struct stm32_usart_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data */
    uint8_t lost;                           /* an overrun that no byte has reported yet; under the port lock */
    uint8_t on;                             /* the clock is on */
};

#endif /* DRV_STM32_USART_H */
