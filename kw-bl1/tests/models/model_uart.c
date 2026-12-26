/* kw-bl1 host tests: the placeholder UART of drivers/serial/xuart.c with the sender of the recovery stream behind it
 * (contract 3.3): it waits for each '?' and then sends exactly the next 512 bytes of the image file; an 'E' from the
 * receiver makes it start again with block 0. Registers: data 0, status 4 (byte received, room to send, idle), control 8,
 * divider 12. The transmitter takes one byte beside the one it is sending. The receiver holds one byte and the sender waits until it was read:
 * losing bytes at a high rate is a matter of the real UART. */
#include <stdio.h>
#include "host.h"

struct uart_knobs uart_k;
char uart_out[4096];
uint32_t uart_out_n, uart_asked;
static uint32_t pos, left, ready, set_up, tx_in;  /* place in the file, bytes left of the block; tx_in: see TX_POLLS */
#define TX_POLLS 3u                                     /* looks at the status that one byte takes on the line */
static uint32_t stale;                                  /* bytes that are there without a '?' */
static double next_ms;                                  /* when the next byte is there */

void uart_start(void)
{
    uart_out_n = uart_asked = pos = left = ready = set_up = tx_in = 0;
    stale = uart_k.stale;
    memset(uart_out, 0, sizeof(uart_out));
}

int uart_sending(void)
{
    return tx_in != 0;
}

uint32_t uart_model_rd(uint32_t off)
{
    if (off == 4) {
        if (tx_in)
            tx_in--;
        ready = stale || (left && (!uart_k.stop_after || pos < uart_k.stop_after) && now_ms() >= next_ms);
        return ready | (tx_in <= TX_POLLS ? 2u : 0) | (tx_in ? 0 : 4u);
    }
    CHECK(off == 0 && ready, "UART: register %X read without a byte", off);
    if (!ready)
        return 0;
    ready = 0;
    if (stale) {
        stale -= stale != FOR_EVER;
        return 0x55;
    }
    left--;
    next_ms = now_ms() + (left == 412 ? uart_k.gap_ms : 0);
    pos++;
    return pos <= uart_k.len ? uart_k.file[pos - 1] : 0xFF;
}

void uart_model_wr(uint32_t off, uint32_t v)
{
    if (off == 8 || off == 12) {
        CHECK(v == (off == 12 ? KW_DT_UART0_DIV : 0x301u), "UART: %u written to register %X", v, off);
        CHECK(!tx_in, "UART: register %X written while a byte is sent", off);
        CHECK(off == 12 || set_up, "UART: switched on without a divider");
        set_up |= off;
        return;
    }
    CHECK(off == 0 && set_up == 12 && tx_in <= TX_POLLS, "UART: register %X written before set-up or without room", off);
    tx_in += TX_POLLS;
    if (uart_out_n < sizeof(uart_out) - 1)
        uart_out[uart_out_n++] = (char)v;
    if (uart_out_n > 1 && uart_out[uart_out_n - 2] == 'E')
        return;                                         /* the reject code after an 'E' */
    if (v == '?') {
        uart_asked++;
        CHECK(!left || uart_k.stop_after, "UART: '?' before the last block was read");
        left = uart_k.file && pos < uart_k.len ? 512 : 0;
        next_ms = now_ms() + uart_k.first_ms;
    } else if (v == 'E') {
        pos = left = 0;
    } else {
        CHECK(v == 'K', "UART: byte %02X sent", v);
    }
}
