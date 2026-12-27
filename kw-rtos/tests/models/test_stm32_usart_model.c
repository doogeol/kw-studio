/* Self test of the model of the USART of the STM32F2: what the driver relies on, and that it reports every misuse. One host
 * thread; the test is its own bus.
 * STM32F2 USART 모델의 자체 테스트다. 드라이버가 의존하는 동작을 검증하고 모델이 잘못된 사용을 빠짐없이 보고하는지 확인한다.
 * 호스트 스레드 하나를 쓰며 테스트 자체가 버스 역할을 한다. */
#include <stdio.h>
#include "stm32_usart_model.h"

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct stm32_usart_model m;
static uint64_t now;
static int level;
static uint32_t violations;

static uint64_t t_now(void *host) { (void)host; return now; }
static void t_irq(void *host, uint32_t line, int l) { (void)host; CHECK(line == 3u); level = l; }
static void t_bad(void *host, const char *what, uint32_t a, uint32_t b) { (void)host; (void)what; (void)a; (void)b; violations++; }
static const struct kw_sim_env env = { .now_us = t_now, .irq_set = t_irq, .violation = t_bad };

static uint32_t rd(uint32_t off) { return stm32_usart_model_ops.read(&m, off, 4); }
static void wr(uint32_t off, uint32_t v) { stm32_usart_model_ops.write(&m, off, 4, v); }
static void pass(uint32_t us) { now += us; stm32_usart_model_ops.tick(&m); }
static uint32_t bad(void) { uint32_t n = violations; violations = 0; return n; }

enum { SR = 0, DR = 4, BRR = 8, CR1 = 12, CR2 = 16, ORE = 8, RXNE = 0x20, TC = 0x40, TXE = 0x80, ON = 0x200C };

static void power_on(uint32_t cr1)
{
    struct kw_sim_model_cfg cfg = { .irq = { 3 }, .param = { 2000000 } };

    stm32_usart_model_init(&m, &env, &cfg);
    wr(BRR, 20);                        /* 100000 baud: 100 us per byte / 100000 baud에서는 바이트당 100 us가 걸린다. */
    wr(CR1, cr1);
    CHECK(bad() == 0u && rd(SR) == (TXE | TC) && !level);
}

static void test_transmit(void)
{
    uint8_t b[4];

    power_on(ON);
    wr(DR, 'a');                        /* on to the shift register at once: DR is free again, TC is off
                                         * 바이트가 곧바로 시프트 레지스터로 옮겨져 DR은 다시 비고 TC는 꺼져 있다. */
    CHECK(rd(SR) == TXE);
    wr(DR, 'b');
    CHECK(rd(SR) == 0u && bad() == 0u);
    pass(99);
    CHECK(stm32_usart_model_take(&m, b, 4) == 0u && rd(SR) == 0u);
    pass(1);
    CHECK(stm32_usart_model_take(&m, b, 4) == 1u && b[0] == 'a' && rd(SR) == TXE);
    pass(100);
    CHECK(stm32_usart_model_take(&m, b, 4) == 1u && b[0] == 'b' && rd(SR) == (TXE | TC));
    stm32_usart_model_freeze(&m, 1);
    wr(DR, 'c');
    wr(DR, 'd');
    pass(5000);
    CHECK(stm32_usart_model_take(&m, b, 4) == 0u && rd(SR) == 0u);
    stm32_usart_model_freeze(&m, 0);
    pass(200);
    CHECK(stm32_usart_model_take(&m, b, 4) == 2u && bad() == 0u);
    wr(CR2, 0x2000);                    /* two stop bits / 정지 비트 2개 */
    wr(CR1, ON | 0x1400);               /* and parity: 12 bits / 패리티까지 포함해 12비트 */
    wr(DR, 'e');
    pass(119);
    CHECK(stm32_usart_model_take(&m, b, 4) == 0u);
    pass(1);
    CHECK(stm32_usart_model_take(&m, b, 4) == 1u && bad() == 0u);
}

static void test_requests(void)
{
    power_on(ON);
    wr(CR1, ON | TXE);                  /* the enable bits stand where the flags do; a free buffer is a request at once
                                         * 활성화 비트의 위치는 해당 플래그와 같다. 버퍼가 비어 있으면 즉시 요청이 발생한다. */
    CHECK(level);
    wr(DR, 'a');
    CHECK(level);
    wr(DR, 'b');
    CHECK(!level);
    pass(100);
    CHECK(level);
    wr(CR1, ON);
    CHECK(!level);
    CHECK(stm32_usart_model_feed(&m, 'x', 0) == 1u && !level);
    wr(CR1, ON | RXNE);                 /* so is a byte that has come before
                                         * 이미 도착한 바이트가 있어도 인터럽트를 켜면 즉시 요청이 발생한다. */
    CHECK(level && (rd(SR) & RXNE) != 0u && rd(DR) == 'x' && !level && bad() == 0u);
}

static void test_overrun(void)
{
    power_on(ON | RXNE);
    CHECK(stm32_usart_model_feed(&m, 'x', 0) == 1u && stm32_usart_model_feed(&m, 'y', 0) == 0u);
    CHECK(rd(SR) == (TXE | TC | RXNE | ORE) && rd(DR) == 'x' && rd(SR) == (TXE | TC) && !level);
    CHECK(stm32_usart_model_feed(&m, 'x', 0) == 1u);
    stm32_usart_model_feed_late(&m, 'y');
    CHECK((rd(SR) & ORE) == 0u && rd(DR) == 'x');
    CHECK(rd(SR) == (TXE | TC | ORE) && level && rd(DR) == 'x' && rd(SR) == (TXE | TC) && !level && bad() == 0u);
    CHECK(stm32_usart_model_feed(&m, 0, 3) == 1u && (rd(SR) & 0xFu) == 3u && rd(DR) == 0u && (rd(SR) & 0xFu) == 0u);
}

static void test_misuse(void)
{
    static uint32_t clock_on;
    struct kw_sim_model_cfg cfg = { .irq = { 3 }, .link = { &clock_on } };

    power_on(ON);
    (void)rd(DR);
    CHECK(bad() == 1u);
    wr(DR, 1);
    wr(DR, 2);
    wr(DR, 3);
    CHECK(bad() == 1u);
    wr(SR, 0);
    CHECK(bad() == 1u);
    wr(CR1, 0x4000);                    /* reserved / 예약됨 */
    CHECK(bad() == 1u);
    (void)rd(0x20);
    CHECK(bad() == 1u);
    wr(CR1, ON);
    pass(1000);
    wr(CR1, 0);
    CHECK(stm32_usart_model_feed(&m, 'x', 0) == 0u);
    wr(DR, 1);
    CHECK(bad() == 1u);
    wr(BRR, 15);
    wr(CR1, ON);
    CHECK(bad() == 1u && stm32_usart_model_reg(&m, BRR) == 15u);
    stm32_usart_model_init(&m, &env, &cfg);
    (void)rd(SR);
    CHECK(bad() == 1u);
    clock_on = 1;
    (void)rd(SR);
    CHECK(bad() == 0u);
}

int main(void)
{
    test_transmit();
    test_requests();
    test_overrun();
    test_misuse();
    printf("\n1 cores, %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
