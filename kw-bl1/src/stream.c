/* kw-bl1: recovery. The image file arrives over the UART in blocks of 512 bytes, each asked for with '?',
 * and is read like a medium. */
#include "bl1.h"

static uint32_t pos;                    /* next block of the stream */

void stream_open(void)
{
    uart_init();
    pos = 0;
}

int stream_read(uint32_t blk, uint8_t *dst)
{
    uint32_t i;
    int c;

    if (blk < pos)
        return -1;
    for (;; pos++) {                    /* blocks before blk are received and overwritten */
        uart_putc('?');                 /* ready for the next 512 bytes: the sender waits for this (contract 3.3) */
        for (i = 0; i < 512; i++) {
            c = uart_getc(i ? 1000 : 2000);
            if (c < 0)
                return -1;
            dst[i] = (uint8_t)c;
        }
        if (pos == blk) {
            pos++;
            return 0;
        }
    }
}
