/* Self test of the model of the invented UART: what drivers rely on, and that it reports every misuse. One host thread;
 * the test is its own bus.
 * 가상 UART 모델의 자체 테스트다. 드라이버가 의존하는 동작과 모든 오사용을 보고하는지 확인한다. 호스트 스레드 하나를 쓰고
 * 테스트가 직접 버스 역할을 한다. */
#include <stdio.h>
#include <string.h>
#include "xuart_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct xuart_model m;
static uint64_t now;
static int level;
static uint32_t violations, gate;

static uint64_t t_now(void *host) { (void)host; return now; }
static void t_irq(void *host, uint32_t line, int l) { (void)host; CHECK(line == 7u); level = l; }
static void t_bad(void *host, const char *what, uint32_t a, uint32_t b) { (void)host; (void)what; (void)a; (void)b; violations++; }
static const struct kw_sim_env env = { .now_us = t_now, .irq_set = t_irq, .violation = t_bad };

static uint32_t rd(uint32_t off) { return xuart_model_ops.read(&m, off, 4); }
static void wr(uint32_t off, uint32_t v) { xuart_model_ops.write(&m, off, 4, v); }
static void pass(uint32_t us) { now += us; xuart_model_ops.tick(&m); }
static uint32_t bad(void) { uint32_t n = violations; violations = 0; return n; }

enum { DATA = 0, STATUS = 4, CTRL = 8, BAUDDIV = 12 };

static void power_on(uint32_t depth, uint32_t erratum)
{
    struct kw_sim_model_cfg cfg = { .irq = { 7 }, .param = { depth, erratum, 33, 1000000 }, .link = { &gate } };
    static uint32_t words[2] = { 0, 2 };

    cfg.link[0] = words;                /* bit 33: bit 1 of the second word / 비트 33은 두 번째 워드의 비트 1이다. */
    xuart_model_init(&m, &env, &cfg);
    wr(BAUDDIV, 10);                    /* 100000 baud: 100 us per byte / 100000 baud에서는 바이트당 100 us가 걸린다. */
    wr(CTRL, 0x301);
    CHECK(bad() == 0u);
}

static void test_transmit(void)
{
    uint8_t b[8];

    power_on(2, 0);
    CHECK(rd(STATUS) == 6u && xuart_model_baud(&m) == 100000u);
    wr(DATA, 'a');                      /* goes on to the shift register at once / 즉시 시프트 레지스터로 넘어간다. */
    wr(DATA, 'b');
    wr(DATA, 'c');
    CHECK(rd(STATUS) == 0u && bad() == 0u);
    wr(DATA, 'd');
    CHECK(bad() == 1u);                 /* full: the byte is lost / 가득 차서 바이트가 유실된다. */
    pass(99);
    CHECK(xuart_model_take(&m, b, 8) == 0u);
    pass(1);
    CHECK(xuart_model_take(&m, b, 8) == 1u && b[0] == 'a' && rd(STATUS) == 2u);
    pass(1000);                         /* one step, two bytes / 한 단계에서 두 바이트를 처리한다. */
    CHECK(xuart_model_take(&m, b, 8) == 2u && b[0] == 'b' && b[1] == 'c' && rd(STATUS) == 6u);
    wr(CTRL, 0x301 | 0x28);             /* parity and two stop bits: 12 bits / 패리티와 정지 비트 두 개를 포함해 12비트다. */
    wr(DATA, 'x');
    pass(119);
    CHECK(xuart_model_take(&m, b, 8) == 0u);
    pass(1);
    CHECK(xuart_model_take(&m, b, 8) == 1u);
    wr(CTRL, 0x341);                    /* flow control: held back / 흐름 제어로 보류된다. */
    xuart_model_hold(&m, 1);
    wr(DATA, 'y');
    pass(5000);
    CHECK(xuart_model_take(&m, b, 8) == 0u && rd(STATUS) == 2u);
    xuart_model_hold(&m, 0);
    pass(100);
    CHECK(xuart_model_take(&m, b, 8) == 1u && bad() == 0u);
    wr(DATA, 'z');
    xuart_model_freeze(&m, 1);
    pass(5000);
    CHECK(xuart_model_take(&m, b, 8) == 0u);
    xuart_model_freeze(&m, 0);
    pass(100);
    CHECK(xuart_model_take(&m, b, 8) == 1u);
    wr(DATA, 'q');
    wr(CTRL, 0);                        /* off: what was on its way is lost / 끄면 전송 중이던 데이터가 사라진다. */
    CHECK(m.aborted == 1u && (rd(STATUS) & 4u) != 0u);
    wr(DATA, 'q');
    CHECK(bad() == 1u);
}

static void test_receive(void)
{
    static const uint8_t in[4] = { 1, 2, 3, 4 };

    power_on(3, 0);
    CHECK(rd(DATA) == 0u && bad() == 1u);
    CHECK(xuart_model_feed(&m, in, 4) == 3u && xuart_model_room(&m) == 0u && level == 0);
    wr(CTRL, 0x303);
    CHECK(level == 1);
    CHECK(rd(DATA) == 1u && xuart_model_feed_err(&m, 9, 1) == 1u);
    CHECK(rd(DATA) == 2u && rd(DATA) == 3u && rd(DATA) == 0x909u && level == 0);     /* OE on the first byte behind the loss
         * 손실 뒤의 첫 바이트에 OE가 표시된다. */
    CHECK(xuart_model_feed_err(&m, 0, 4) == 1u && rd(DATA) == 0x400u && bad() == 0u);
    CHECK(xuart_model_feed(&m, in, 1) == 1u && level == 1);
    wr(CTRL, 0);
    CHECK(level == 0 && rd(STATUS) == 6u && xuart_model_feed(&m, in, 1) == 0u);
}

static void test_interrupt_and_registers(void)
{
    power_on(2, 0);
    wr(CTRL, 0x305);
    CHECK(level == 1);                  /* the transmit FIFO has room / 송신 FIFO에 자리가 있다. */
    wr(DATA, 1);
    wr(DATA, 2);
    CHECK(level == 1);
    wr(DATA, 3);
    CHECK(level == 0);
    pass(100);
    CHECK(level == 1);
    CHECK(bad() == 0u);
    wr(STATUS, 1);
    CHECK(bad() == 1u);                 /* read only / 읽기 전용 */
    wr(CTRL, 0x400);
    CHECK(bad() == 1u);                 /* reserved / 예약됨 */
    wr(BAUDDIV, 0x100000);
    CHECK(bad() >= 1u);
    (void)xuart_model_ops.read(&m, STATUS, 1);
    CHECK(bad() == 1u);
    (void)rd(0x10);
    CHECK(bad() == 1u);
}

static void test_erratum_and_clock(void)
{
    uint8_t b[2];
    struct kw_sim_model_cfg cfg = { .irq = { 7 }, .link = { &gate } };

    power_on(0, 1);
    wr(DATA, 'e');
    pass(5000);
    CHECK(xuart_model_take(&m, b, 2) == 0u);
    wr(BAUDDIV, 10);                    /* again, now with EN: the transmitter starts
                                         * 이번에는 EN을 설정해 다시 시도하면 송신기가 시작된다. */
    pass(100);
    CHECK(xuart_model_take(&m, b, 2) == 1u && bad() == 0u);

    xuart_model_init(&m, &env, &cfg);
    CHECK(rd(STATUS) == 0u && bad() == 1u);
    wr(CTRL, 1);
    CHECK(bad() == 1u && xuart_model_reg(&m, CTRL) == 0u);
    gate = 1;
    wr(CTRL, 1);
    CHECK(bad() == 1u);                 /* EN without a divider / 분주값 없이 EN을 설정한다. */
    CHECK(rd(STATUS) == 6u && bad() == 0u);
}

int main(void)
{
    test_transmit();
    test_receive();
    test_interrupt_and_registers();
    test_erratum_and_clock();
    printf("%d cores, %d checks, %d failures\n", 1, checks, failures);
    return failures != 0;
}
