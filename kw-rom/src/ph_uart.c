/* kw-rom: UART of the recovery stream, PLACEHOLDER: the real IP is unknown. The four registers are invented: 0x00 data,
 * 0x04 status (bit 0 byte received, bit 1 transmitter idle: nothing waits and the last stop bit is out), 0x08 divider,
 * 0x0C control (bit 0 receiver, bit 1 transmitter). A driver for the real UART replaces this file and keeps the four
 * functions of rom.h with all they promise there. */
#include "rom.h"
#define U(off)     rd32(KW_CHIP_UART_BASE + (off))
#define UW(off, v) wr32(KW_CHIP_UART_BASE + (off), (v))

void uart_init(void)
{
    uint32_t n = TMO(1);

    UW(8, KW_CHIP_UART_DIV);
    UW(12, 3);
    while ((U(4) & 1u) && --n)          /* the rest of a broken transfer must not become the start of the next one */
        (void)U(0);
}

void uart_flush(void)
{
    uint32_t n = TMO(10);

    while (!(U(4) & 2u) && --n)
        chip_wdt_kick();
}

void uart_putc(uint32_t c)
{
    uart_flush();                       /* no FIFO here: the next byte can only follow when the last one is out */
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
