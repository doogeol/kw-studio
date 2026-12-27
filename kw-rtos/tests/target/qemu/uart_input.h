/* Input from the runner, and what else a machine of QEMU does in its own way.
 * 실행기의 입력과 QEMU 머신별 동작 차이 */
#ifndef UART_INPUT_H
#define UART_INPUT_H

#include <stdint.h>
#include <kw/console.h>
#include "devicetree_generated.h"

/* Its transmitter takes no time either: nothing ever waits for it, on the chip a byte takes 10 bits.
 * 송신도 즉시 끝나므로 송신기를 기다릴 일이 없다. 실제 칩에서는 한 바이트를 보내는 데 10비트 전송 시간이 걸린다. */
#ifdef KW_DT_USART1_REG_BASE
#define UART_SENDS_AT_ONCE 1
#else
#define UART_SENDS_AT_ONCE 0
#endif

/* Behind kw_dev_init(), with interrupts masked. QEMU's USART of the STM32F2 loses what comes while it is off, so the runner waits
 * for this line (INPUT_WAITS in tests/emu/qemu/run_qemu.py), and the program until the first byte is there: no time limit but the
 * one of the runner. The other machines keep the bytes.
 * kw_dev_init() 뒤에 인터럽트를 마스킹한 상태에서 호출한다. QEMU의 STM32F2 USART는 꺼진 동안 들어온 데이터를 잃는다. 그래서
 * 실행기는 이 줄이 출력될 때까지 기다리고(tests/emu/qemu/run_qemu.py의 INPUT_WAITS), 프로그램은 첫 바이트가 도착할 때까지
 * 기다린다. 시간 제한은 실행기에만 있다. 다른 머신은 바이트를 보관한다. */
static inline void uart_input_wait(void)
{
#ifdef KW_DT_USART1_REG_BASE
    kw_console_puts("ready\n");
    while ((*(volatile uint32_t *)KW_DT_USART1_REG_BASE & 0x20u) == 0u) { }    /* SR.RXNE */
#endif
}

#endif /* UART_INPUT_H */
