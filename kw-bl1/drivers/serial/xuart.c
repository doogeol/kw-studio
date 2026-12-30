/* kw-bl1: driver "xuart", class serial, for a PLACEHOLDER UART: the real IP is unknown, the registers are invented: data at 0,
 * status at 4 (bit 0 = byte received, bit 1 = room in the transmit FIFO, bit 2 = transmitter idle, the last stop bit is out),
 * control at 8 (bit 0 = on, bits 9:8 = data bits - 5), input clock / baud at 12. 8N1, no flow control, no interrupt. The depth of
 * the FIFOs is unknown: BL1 relies on one byte in each direction. A real UART gets a driver of its own beside this one. In the
 * build only when the board names the UART as kw,recovery-uart.
 * kw-bl1의 serial 클래스 드라이버 "xuart"는 가상 UART용이다. 실제 IP는 알려지지 않아 레지스터를 가정했다. 오프셋 0은 데이터,
 * 4는 상태(비트 0은 바이트 수신, 비트 1은 송신 FIFO에 여유 있음, 비트 2는 마지막 정지 비트까지 내보내 송신기가 유휴 상태임),
 * 8은 제어(비트 0은 켜기, 비트 9:8은 데이터 비트 수 - 5), 12는 입력 클록 / 전송 속도다. 8N1이며 흐름 제어나 인터럽트는 없다.
 * FIFO 깊이를 모르므로 BL1은 방향별로 한 바이트만 사용한다. 실제 UART는 이 드라이버 옆에 전용 드라이버를 추가한다. 보드가
 * UART를 kw,recovery-uart로 지정한 경우에만 빌드한다. */
#include <kw/driver.h>
#include <kw/drivers/serial.h>

enum { DATA = 0, STATUS = 4, CTRL = 8, BAUDDIV = 12 };
#define ST_RXNE   1u
#define ST_TXNF   2u
#define ST_TXIDLE 4u
#define CTRL_8N1  0x301u

static void xuart_init(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n = TMO(1);

    wr32(c->base + BAUDDIV, c->div);
    wr32(c->base + CTRL, CTRL_8N1);
    while ((rd32(c->base + STATUS) & ST_RXNE) && --n)   /* noise, or the rest of a broken transfer: it would shift the
                                                         * 잡음이나 끊긴 전송의 잔여 바이트다. */
        (void)rd32(c->base + DATA);                     /* next block by a byte / 그대로 두면 다음 블록이 한 바이트 밀린다. */
}

static void xuart_flush(const struct kw_device *dev)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    while (!(rd32(c->base + STATUS) & ST_TXIDLE) && --n)
        kw_wdt_feed();
}

static void xuart_putc(const struct kw_device *dev, uint32_t ch)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    while (!(rd32(c->base + STATUS) & ST_TXNF) && --n)
        kw_wdt_feed();
    if (n)                              /* a transmitter without room after that time gets nothing: the byte is dropped
                                         * 그 시간 뒤에도 송신기에 여유가 없으면 바이트를 보내지 않고 버린다. */
        wr32(c->base + DATA, ch);
}

static int xuart_getc(const struct kw_device *dev, uint32_t ms)
{
    const struct xuart_cfg *c = dev->cfg;
    uint32_t n;

    for (; ms; ms--) {
        kw_wdt_feed();                  /* once per millisecond of waiting / 대기하는 동안 1밀리초마다 한 번 */
        for (n = KW_POLLS_PER_MS; n; n--)
            if (rd32(c->base + STATUS) & ST_RXNE)
                return (int)(rd32(c->base + DATA) & 0xFFu);
    }
    return -1;
}

const struct kw_uart_ops xuart_api = {
    .init = xuart_init,
    .putc = xuart_putc,
    .flush = xuart_flush,
    .getc = xuart_getc,
};
