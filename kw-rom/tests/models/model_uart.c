/* Host tests: PLACEHOLDER UART of drivers/serial/xuart.c and the sender of the recovery stream at the other end of the line.
 *
 * UART: 0x00 data, 0x04 status (bit 0 byte received, bit 1 room to send, bit 2 transmitter idle), 0x08 control, 0x0C divider.
 * The unit has FIFOs, whose depth nobody told the ROM: here both are as small as they can be. The receiver holds one byte: a
 * second one that arrives before the first was read overwrites it. The transmitter takes one byte beside the one it is sending.
 * Whoever writes divider or control while a byte is being sent spoils that byte: a failure.
 * Sender: gives the next 512 bytes of its file for each '?' and nothing unasked (contract 3.3). After 'E' and the
 * reject code it starts again from the beginning of the file.
 * 호스트 테스트에서 drivers/serial/xuart.c의 PLACEHOLDER UART와 반대쪽 복구 스트림 송신자를 모델링한다. UART 레지스터는 0x00
 * 데이터, 0x04 상태(비트 0 바이트 수신, 1 송신 여유, 2 송신기 유휴), 0x08 제어, 0x0C 분주기다. ROM은 FIFO 깊이를 모르므로 두
 * FIFO를 가능한 한 작게 둔다. 수신기는 한 바이트만 보관한다. 첫 바이트를 읽기 전에 두 번째가 도착하면 덮어쓴다. 송신기는
 * 보내는 바이트 외에 한 바이트를 더 받는다. 전송 중에 분주기나 제어 레지스터에 쓰면 해당 바이트가 손상돼 실패한다. 송신자는
 * '?'마다 파일의 다음 512바이트를 보내며 요청이 없으면 보내지 않는다(규약 3.3). 'E'와 거부 코드 뒤에는 파일 처음부터 다시
 * 시작한다. */
#include "harness.h"

#define NEVER UINT64_MAX

struct uart uart;
static uint32_t div_reg, ctrl, held, pos, block_end;
static int full, code_follows, paused;
static uint64_t tx_done, next_rx;

static uint64_t byte_time(void)                 /* 10 bits; the reference UART divides the reset clock by the divider
                                                 * 10비트다. 참조 UART는 리셋 클럭을 분주기 값으로 나눈다. */
{
    return 10u * (uint64_t)KW_DT_UART0_DIV;
}

void uart_model_reset(void)
{
    div_reg = ctrl = pos = block_end = 0;
    full = uart.stale;
    held = 0x4B;                                /* could be the first byte of an image / 이미지의 첫 바이트일 수 있다 */
    code_follows = paused = 0;
    tx_done = 0;
    next_rx = NEVER;
}

static uint64_t gap_before(uint32_t at)         /* once in a start / 한 번 부팅할 때 한 번 */
{
    if (paused || !uart.gap_ms || at != uart.gap_at)
        return 0;
    paused = 1;
    return MS(uart.gap_ms);
}

static void receive(void)
{
    while (now >= next_rx) {
        held = uart.file[pos++];
        full = 1;
        next_rx = pos < block_end ? next_rx + byte_time() + gap_before(pos) : NEVER;
    }
}

static void sender_hears(uint32_t c)
{
    if (code_follows) {
        code_follows = 0;
        pos = block_end = 0;
        next_rx = NEVER;
    } else if (c == 'E') {
        code_follows = 1;
    } else if (c == '?' && uart.file && pos < uart.len) {
        CHECK(next_rx == NEVER, "the ROM asks for a block before the last one has arrived");
        block_end = pos + 512 < uart.len ? pos + 512 : uart.len;
        next_rx = tx_done + byte_time() + gap_before(pos);
    }
}

void uart_end(void)                             /* an image may set up the UART at once and would cut the byte off
                                                 * 이미지가 즉시 UART를 설정하면 이 바이트의 전송이 끊긴다 */
{
    CHECK(now >= tx_done, "the last byte is still on the line at the jump");
}

static int room(void)                           /* the byte being sent, and no other one behind it
                                                 * 전송 중인 바이트 하나뿐이며 뒤에 다른 바이트가 없다 */
{
    return !uart.tx_dead && now + byte_time() >= tx_done;
}

uint32_t uart_rd(uint32_t off, uint32_t size)
{
    CHECK(size == 4 && div_reg == KW_DT_UART0_DIV && ctrl == 0x301, "UART register %02x read before the UART was set up", off);
    receive();
    if (off == 0x04)
        return (uint32_t)full | (room() ? 2u : 0u) | (!uart.tx_dead && now >= tx_done ? 4u : 0u);
    CHECK(off == 0x00, "UART register %02x read", off);
    CHECK(full, "UART data read while there is none");
    full = 0;
    return held;
}

void uart_wr(uint32_t off, uint32_t size, uint32_t v)
{
    CHECK(size == 4, "UART register %02x written with size %u", off, size);
    if (off == 0x0C) {
        CHECK(now >= tx_done, "the UART is set up again while a byte is being sent");
        div_reg = v;
    } else if (off == 0x08) {
        CHECK(now >= tx_done, "the UART is set up again while a byte is being sent");
        CHECK(div_reg, "the UART is switched on without a divider");
        ctrl = v;
    } else if (off == 0x00) {
        CHECK(!uart.tx_dead, "UART byte %02x written to a transmitter that is not ready", v);   /* serial.h: it is dropped
             * serial.h에 따라 버린다 */
        CHECK(ctrl & 1u, "UART byte %02x written to a UART that is off", v);
        CHECK(uart.tx_dead || room(), "UART byte %02x written while the transmitter has no room", v);
        if (uart.tx_dead)
            return;
        tx_done = (now > tx_done ? now : tx_done) + byte_time();
        if (run.answer_len < sizeof(run.answer) - 1)
            run.answer[run.answer_len++] = (char)v;
        else                                    /* keep the end of a long dialogue / 긴 대화의 끝부분을 유지한다 */
            run.answer[sizeof(run.answer) - 2] = (char)v;
        sender_hears(v & 0xFFu);
    } else {
        t_fail("UART register %02x written", off);
    }
}
