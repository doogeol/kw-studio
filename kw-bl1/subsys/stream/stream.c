/* kw-bl1: recovery. The image file arrives over the UART in blocks of 512 bytes, each asked for with '?',
 * and is read like a medium.
 * kw-bl1 복구 절차다. UART로 이미지 파일을 512바이트 블록 단위로 받으며 블록마다 '?'로 요청한다. 매체와 같은 방식으로 읽는다. */
#include <kw/driver.h>
#include <kw/boot_share.h>
#include <kw/stream.h>
#include <kw/typed.h>

static uint32_t pos;                    /* next block of the stream / 스트림의 다음 블록 */

void stream_open(void)
{
    kw_uart_init(KW_HANDLE(RECOVERY_UART));
    pos = 0;
}

int stream_read(uint32_t blk, uint8_t *dst)
{
    uint32_t i;
    int c;

    if (blk < pos || blk >= KW_SLOT_FW >> 9)            /* gone by, or behind the largest file
                                                         * 이미 지나갔거나 가장 큰 파일의 끝을 넘은 블록 */
        return -1;
    for (;; pos++) {                    /* blocks before blk are received and overwritten / blk 앞의 블록은 받아서 덮어쓴다 */
        kw_uart_putc(KW_HANDLE(RECOVERY_UART), '?');    /* ready for the next 512 bytes: the sender waits for this (contract 3.3)
                                                     * 다음 512바이트를 받을 준비가 되었다. 송신자는 이 신호를 기다린다(규약
                                                     * 3.3). */
        for (i = 0; i < 512; i++) {
            c = kw_uart_getc(KW_HANDLE(RECOVERY_UART), i ? 1000 : 2000);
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

void stream_reply(int accepted, uint32_t reason)
{
    kw_uart_putc(KW_HANDLE(RECOVERY_UART), accepted ? 'K' : 'E');
    if (!accepted)
        kw_uart_putc(KW_HANDLE(RECOVERY_UART), reason);
    kw_uart_flush(KW_HANDLE(RECOVERY_UART));
}
