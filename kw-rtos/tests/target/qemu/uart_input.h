/* Input from the runner, and what else a machine of QEMU does in its own way. */
#ifndef UART_INPUT_H
#define UART_INPUT_H

#include <stdint.h>
#include <kw/console.h>
#include "devicetree_generated.h"

/* Its transmitter takes no time either: nothing ever waits for it, on the chip a byte takes 10 bits. */
#ifdef KW_DT_USART1_REG_BASE
#define UART_SENDS_AT_ONCE 1
#else
#define UART_SENDS_AT_ONCE 0
#endif

/* Behind kw_dev_init(), with interrupts masked. QEMU's USART of the STM32F2 loses what comes while it is off, so the runner waits
 * for this line (INPUT_WAITS in tests/emu/qemu/run_qemu.py), and the program until the first byte is there: no time limit but the
 * one of the runner. The other machines keep the bytes. */
static inline void uart_input_wait(void)
{
#ifdef KW_DT_USART1_REG_BASE
    kw_console_puts("ready\n");
    while ((*(volatile uint32_t *)KW_DT_USART1_REG_BASE & 0x20u) == 0u) { }    /* SR.RXNE */
#endif
}

#endif /* UART_INPUT_H */
