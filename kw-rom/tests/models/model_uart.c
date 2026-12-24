/* Host tests: PLACEHOLDER UART of drivers/serial/xuart.c and the sender of the recovery stream at the other end of the line.
 *
 * UART: 0x00 data, 0x04 status (bit 0 byte received, bit 1 transmitter idle), 0x08 divider, 0x0C control. The receiver
 * holds one byte: a second one that arrives before the first was read overwrites it, like on a UART without FIFO.
 * Whoever writes divider or control while a byte is being sent spoils that byte: a failure.
 * Sender: gives the next 512 bytes of its file for each '?' and nothing unasked (contract 3.3). After 'E' and the
 * reject code it starts again from the beginning of the file. */
#include "harness.h"

#define NEVER UINT64_MAX

struct uart uart;
static uint32_t div_reg, ctrl, held, pos, block_end;
static int full, code_follows, paused;
static uint64_t tx_done, next_rx;

static uint64_t byte_time(void)                 /* 10 bits; the reference UART divides the reset clock by the divider */
{
    return 10u * (uint64_t)KW_DT_UART0_DIV;
}

void uart_model_reset(void)
{
    div_reg = ctrl = pos = block_end = 0;
    full = uart.stale;
    held = 0x4B;                                /* could be the first byte of an image */
    code_follows = paused = 0;
    tx_done = 0;
    next_rx = NEVER;
}

static uint64_t gap_before(uint32_t at)         /* once in a start */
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

void uart_end(void)                             /* an image may set up the UART at once and would cut the byte off */
{
    CHECK(now >= tx_done, "the last byte is still on the line at the jump");
}

uint32_t uart_rd(uint32_t off, uint32_t size)
{
    CHECK(size == 4 && div_reg == KW_DT_UART0_DIV && ctrl == 3, "UART register %02x read before the UART was set up", off);
    receive();
    if (off == 0x04)
        return (uint32_t)full | (!uart.tx_dead && now >= tx_done ? 2u : 0u);
    CHECK(off == 0x00, "UART register %02x read", off);
    CHECK(full, "UART data read while there is none");
    full = 0;
    return held;
}

void uart_wr(uint32_t off, uint32_t size, uint32_t v)
{
    CHECK(size == 4, "UART register %02x written with size %u", off, size);
    if (off == 0x08) {
        CHECK(now >= tx_done, "the UART is set up again while a byte is being sent");
        div_reg = v;
    } else if (off == 0x0C) {
        CHECK(now >= tx_done, "the UART is set up again while a byte is being sent");
        ctrl = v;
    } else if (off == 0x00) {
        CHECK(!uart.tx_dead, "UART byte %02x written to a transmitter that is not ready", v);   /* serial.h: it is dropped */
        CHECK(now >= tx_done, "UART byte %02x written while another one is being sent", v);
        if (uart.tx_dead)
            return;
        tx_done = now + byte_time();
        if (run.answer_len < sizeof(run.answer) - 1)
            run.answer[run.answer_len++] = (char)v;
        else                                    /* keep the end of a long dialogue */
            run.answer[sizeof(run.answer) - 2] = (char)v;
        sender_hears(v & 0xFFu);
    } else {
        t_fail("UART register %02x written", off);
    }
}
