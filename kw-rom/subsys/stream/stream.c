/* kw-rom: recovery. The image file arrives over the UART in blocks of 512 bytes, each asked for with '?',
 * and is read like a medium. */
#include <kw/rom.h>
#include <kw/drivers/serial.h>

static uint32_t pos;                    /* next block of the stream */

void stream_open(void)
{
    kw_uart_init(KW_DEV_RECOVERY_UART);
    pos = 0;
}

int stream_read(uint32_t blk, uint8_t *dst)
{
    uint32_t i;
    int c;

    if (blk < pos || blk >= KW_SLOT_FW >> 9)            /* gone by, or behind the largest file */
        return -1;
    for (;; pos++) {                    /* blocks before blk are received and overwritten */
        kw_uart_putc(KW_DEV_RECOVERY_UART, '?');        /* ready for the next 512 bytes: the sender waits for it, contract 3.3 */
        for (i = 0; i < 512; i++) {
            c = kw_uart_getc(KW_DEV_RECOVERY_UART, i ? 1000 : 2000);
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
