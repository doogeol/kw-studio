/* kw-bl1: PLACEHOLDER UART: the real IP is unknown, the registers are invented: data at 0, status at 4 (bit 0 = byte
 * received, bit 1 = room to send), divider at 8, control at 12 (bits 1:0 = receiver and transmitter on). 8N1, no
 * flow control. A chip with a real UART names another driver (KW_UART in its chip.cmake), which defines the same three
 * functions. Used only with KW_BL1_STREAM. */
#include "bl1.h"
#define U(off)     rd32(KW_CHIP_UART_BASE + (off))
#define UW(off, v) wr32(KW_CHIP_UART_BASE + (off), (v))

void uart_init(void)
{
    UW(8, KW_CHIP_UART_DIV);
    UW(12, 3);
}

void uart_putc(uint32_t c)
{
    uint32_t n = TMO(10);

    while (!(U(4) & 2u) && --n)
        chip_wdt_kick();
    UW(0, c);
}

int uart_getc(uint32_t ms)
{
    uint32_t n;

    for (; ms; ms--) {
        chip_wdt_kick();                /* once per millisecond of waiting */
        for (n = KW_POLLS_PER_MS; n; n--)
            if (U(4) & 1u)
                return (int)(U(0) & 0xFFu);
    }
    return -1;
}
