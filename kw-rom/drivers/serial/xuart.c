/* kw-rom: UART of the recovery stream, PLACEHOLDER: the real IP is unknown and the registers are invented. A driver for the
 * real UART replaces this file; include/kw/drivers/serial.h says what the ROM relies on. The unit has FIFOs of unknown depth and
 * interrupt enables: the ROM polls, never switches an interrupt on, and relies on no more than one byte in each direction. */
#include <kw/driver.h>
#include <kw/drivers/serial.h>

enum { DATA = 0x00, STATUS = 0x04, CTRL = 0x08, BAUDDIV = 0x0C };
#define ST_RXNE   1u                    /* a byte waits in DATA / DATA에 바이트 하나가 대기 중이다 */
#define ST_TXNF   2u                    /* the transmit FIFO has room / 송신 FIFO에 자리가 있다. */
#define ST_TXIDLE 4u                    /* nothing waits and the last stop bit is out
                                         * 대기 중인 데이터가 없고 마지막 정지 비트까지 나갔다 */
#define CTRL_8N1  0x301u                /* bit 0 = on, bits 9:8 = data bits - 5; no parity, one stop bit, no interrupt
                                         * 비트 0은 켜짐, 비트 9:8은 데이터 비트 수 - 5다. 패리티 없이 정지 비트 하나를 쓰며
                                         * 인터럽트는 끈다. */

static void xuart_init(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(1);

    wr32(base + BAUDDIV, c->div);
    wr32(base + CTRL, CTRL_8N1);
    while ((rd32(base + STATUS) & ST_RXNE) && --n)      /* the rest of a broken transfer must not become the start of the
                                                         * 끊긴 전송의 나머지가 */
        (void)rd32(base + DATA);                        /* next one / 다음 전송의 시작이 되면 안 된다 */
}

static void xuart_flush(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(10);

    while (!(rd32(base + STATUS) & ST_TXIDLE) && --n)
        kw_wdt_feed();
}

static void xuart_putc(const struct kw_device *dev, uint32_t byte)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n = TMO(10);

    while (!(rd32(base + STATUS) & ST_TXNF) && --n)
        kw_wdt_feed();
    if (n)                              /* not after a wait that ended without room: serial.h, the byte is dropped
                                         * 기다려도 공간이 없었다면 보내지 않고 바이트를 버린다(serial.h 참고) */
        wr32(base + DATA, byte);
}

static int xuart_getc(const struct kw_device *dev, uint32_t ms)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t base = c->base, n;

    for (; ms; ms--) {
        kw_wdt_feed();                 /* once per millisecond of waiting / 대기하는 동안 1밀리초마다 한 번 */
        for (n = KW_POLLS_PER_MS; n; n--)
            if (rd32(base + STATUS) & ST_RXNE)
                return (int)(rd32(base + DATA) & 0xFFu);
    }
    return -1;
}

const struct kw_uart_ops xuart_api = {
    .init = xuart_init, .putc = xuart_putc, .getc = xuart_getc, .flush = xuart_flush
};
