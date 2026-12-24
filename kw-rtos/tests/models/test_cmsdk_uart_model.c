/* Self test of the model of the CMSDK UART: what the driver relies on, and that it reports every misuse. One host thread;
 * the test is its own bus. */
#include <stdio.h>
#include "cmsdk_uart_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct cmsdk_uart_model m;
static uint64_t now;
static int level[2];
static uint32_t violations;

static uint64_t t_now(void *host) { (void)host; return now; }
static void t_irq(void *host, uint32_t line, int l) { (void)host; CHECK(line == 3u || line == 4u); level[line & 1u] = l; }
static void t_bad(void *host, const char *what, uint32_t a, uint32_t b) { (void)host; (void)what; (void)a; (void)b; violations++; }
static const struct kw_sim_env env = { .now_us = t_now, .irq_set = t_irq, .violation = t_bad };
#define RX_LINE level[1]
#define TX_LINE level[0]

static uint32_t rd(uint32_t off) { return cmsdk_uart_model_ops.read(&m, off, 4); }
static void wr(uint32_t off, uint32_t v) { cmsdk_uart_model_ops.write(&m, off, 4, v); }
static void pass(uint32_t us) { now += us; cmsdk_uart_model_ops.tick(&m); }
static uint32_t bad(void) { uint32_t n = violations; violations = 0; return n; }

enum { DATA = 0, STATE = 4, CTRL = 8, INT = 12, BAUDDIV = 16 };

static void power_on(uint32_t ctrl)
{
    struct kw_sim_model_cfg cfg = { .irq = { 3, 4 }, .param = { 2000000 } };

    cmsdk_uart_model_init(&m, &env, &cfg);
    wr(BAUDDIV, 20);                    /* 100000 baud: 100 us per byte */
    wr(CTRL, ctrl);
    CHECK(bad() == 0u && rd(STATE) == 0u && rd(INT) == 0u);
}

static void test_transmit(void)
{
    uint8_t b[4];

    power_on(0x3);
    wr(DATA, 'a');                      /* goes on to the shift register at once: the buffer is free again */
    CHECK(rd(STATE) == 0u);
    wr(DATA, 'b');
    CHECK(rd(STATE) == 1u && bad() == 0u);
    pass(99);
    CHECK(cmsdk_uart_model_take(&m, b, 4) == 0u && rd(STATE) == 1u);
    pass(1);
    CHECK(cmsdk_uart_model_take(&m, b, 4) == 1u && b[0] == 'a' && rd(STATE) == 0u);
    wr(DATA, 'c');
    pass(500);                          /* one step, two bytes */
    CHECK(cmsdk_uart_model_take(&m, b, 4) == 2u && b[0] == 'b' && b[1] == 'c');
    cmsdk_uart_model_freeze(&m, 1);
    wr(DATA, 'd');
    wr(DATA, 'e');
    pass(5000);
    CHECK(cmsdk_uart_model_take(&m, b, 4) == 0u && rd(STATE) == 1u);
    cmsdk_uart_model_freeze(&m, 0);
    pass(200);
    CHECK(cmsdk_uart_model_take(&m, b, 4) == 2u && bad() == 0u);
}

static void test_requests(void)
{
    power_on(0x3);
    wr(CTRL, 0x7);                      /* transmit interrupt on, buffer free: no event, no request */
    pass(10);
    CHECK(!TX_LINE && rd(INT) == 0u);
    wr(DATA, 'a');                      /* full, and free again when the byte has moved on */
    CHECK(TX_LINE && !RX_LINE && rd(INT) == 1u);
    wr(DATA, 'b');
    CHECK(rd(INT) == 1u);               /* writing does not clear it */
    wr(INT, 1);
    CHECK(!TX_LINE && rd(INT) == 0u);
    pass(100);
    CHECK(TX_LINE);
    wr(CTRL, 0x3);
    CHECK(TX_LINE);                     /* what was raised stays */
    wr(INT, 0xF);
    CHECK(!TX_LINE);
    CHECK(cmsdk_uart_model_feed(&m, 'x') == 1u && !RX_LINE);
    wr(CTRL, 0xB);
    CHECK(!RX_LINE);                    /* the byte came before the interrupt was on */
    CHECK(cmsdk_uart_model_feed(&m, 'y') == 0u && RX_LINE && rd(STATE) == 0xAu && rd(DATA) == 'y');
    CHECK(rd(STATE) == 0x8u && RX_LINE);
    wr(STATE, 8);
    wr(INT, 2);
    CHECK(rd(STATE) == 0u && !RX_LINE && bad() == 0u);
}

static void test_misuse(void)
{
    static uint32_t clock_on;
    struct kw_sim_model_cfg cfg = { .irq = { 3, 4 }, .link = { &clock_on } };

    power_on(0x3);
    (void)rd(DATA);
    CHECK(bad() == 1u);
    wr(DATA, 1);
    wr(DATA, 2);
    wr(DATA, 3);
    CHECK(bad() == 1u && (rd(STATE) & 4u) != 0u);
    wr(STATE, 1);                       /* read-only bit */
    CHECK(bad() == 1u);
    wr(CTRL, 0x80);
    CHECK(bad() == 1u);
    (void)rd(0x14);
    CHECK(bad() == 1u);
    (void)cmsdk_uart_model_ops.read(&m, DATA, 1);
    CHECK(bad() == 1u);
    wr(CTRL, 0x3);
    pass(1000);
    wr(CTRL, 0);
    wr(DATA, 1);
    CHECK(bad() == 1u);
    wr(BAUDDIV, 15);
    wr(CTRL, 1);
    CHECK(bad() == 1u && cmsdk_uart_model_reg(&m, BAUDDIV) == 15u && cmsdk_uart_model_reg(&m, CTRL) == 1u);
    cmsdk_uart_model_init(&m, &env, &cfg);
    (void)rd(STATE);
    CHECK(bad() == 1u);
    clock_on = 1;
    (void)rd(STATE);
    CHECK(bad() == 0u && cmsdk_uart_model_feed(&m, 'x') == 0u);         /* the receiver is off */
}

int main(void)
{
    test_transmit();
    test_requests();
    test_misuse();
    printf("\n1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
