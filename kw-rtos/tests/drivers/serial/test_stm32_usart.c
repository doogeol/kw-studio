/* Host test: the driver of the USART of the STM32F2, with the serial class on the real kernel. The class itself is tested by
 * test_serial.c; here is what is particular to this block: buffers of one byte, requests that are levels on one line, an overrun
 * that is reported at the byte before the gap or alone, parity in the data register, TC.
 * 실제 커널의 serial 클래스와 함께 STM32F2 USART 드라이버를 호스트에서 시험한다. 클래스 자체는 test_serial.c에서 시험한다.
 * 여기서는 이 블록의 특징인 1바이트 버퍼, 라인 하나를 공유하는 레벨 방식의 요청, 유실 직전 바이트와 함께 또는 단독으로
 * 보고되는 오버런, 데이터 레지스터의 패리티, TC를 확인한다. */
#include "kw_test_pool.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/drivers/serial.h>
#include <kw/kw_arch.h>
#include "kw_sim.h"
#include "kw_sim_bus.h"
#include "stm32_usart_model.h"
#include "serial/stm32_usart.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

#define UART (&kw_dev_usart1)
#define RX KW_CFG_SERIAL_RX_RING
#define TX KW_CFG_SERIAL_TX_RING

static struct stm32_usart_model m;
static uint8_t out[2000], in[2000];

/* ---- the far end, while the cores run -------------------------------------------------------------------
 * 코어 실행 중의 통신 상대편 */
struct far { uint8_t byte, errors; uint8_t *buf; uint32_t n, r; int op; };

static void far_fn(void *arg)
{
    struct far *f = arg;

    if (f->op == 0)
        f->r = stm32_usart_model_feed(&m, f->byte, f->errors);
    else if (f->op == 1)
        f->r = stm32_usart_model_take(&m, f->buf, f->n);
    else if (f->op == 3)
        stm32_usart_model_feed_late(&m, f->byte);
    else
        stm32_usart_model_freeze(&m, (int)f->n);
}
static uint32_t feed(uint8_t byte) { struct far f = { .byte = byte }; kw_sim_bus_call(far_fn, &f); return f.r; }
static uint32_t feed_bad(uint8_t byte, uint8_t e) { struct far f = { .byte = byte, .errors = e }; kw_sim_bus_call(far_fn, &f); return f.r; }
static void feed_late(uint8_t byte) { struct far f = { .byte = byte, .op = 3 }; kw_sim_bus_call(far_fn, &f); }
static uint32_t take(uint8_t *b, uint32_t n) { struct far f = { .buf = b, .n = n, .op = 1 }; kw_sim_bus_call(far_fn, &f); return f.r; }
static void freeze(uint32_t on) { struct far f = { .n = on, .op = 2 }; kw_sim_bus_call(far_fn, &f); }

static uint32_t take_all(uint8_t *b, uint32_t n)
{
    uint32_t got = 0, r, quiet;

    for (quiet = 0; got < n && quiet < 200u; quiet = r != 0u ? 0u : quiet + 1u) {
        r = take(b + got, n - got);
        got += r;
        if (got < n)
            (void)kw_thread_sleep(1);
    }
    return got;
}

/* ---- boot: polled -----------------------------------------------------------------------------------------
 * 부팅 중에는 폴링 사용 */
void kw_test_boot(void)
{
    static struct kw_sim_region r = { KW_DT_USART1_REG_BASE, 0x400, &stm32_usart_model_ops, &m, "uart0" };
    struct kw_sim_model_cfg cfg = { .irq = { KW_DT_USART1_IRQ } };
    uint8_t b[8];

    kw_sim_bus_reset();
    stm32_usart_model_init(&m, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&r) == KW_OK);
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(KW_DT_CONSOLE));
    CHECK(stm32_usart_model_reg(&m, STM32_USART_BRR) == 521u);        /* 60 MHz / 115200 */
    CHECK(stm32_usart_model_reg(&m, STM32_USART_CR1) ==
          (STM32_USART_CR1_UE | STM32_USART_CR1_TE | STM32_USART_CR1_RE | (RX > 0 ? STM32_USART_CR1_RXNEIE : 0u)));
    kw_console_puts("boot\n");
    kw_sim_time_advance(1000);
    CHECK(stm32_usart_model_take(&m, b, 8) == 5u && memcmp(b, "boot\n", 5) == 0);
}

/* ---- tests --------------------------------------------------------------------------------------------------
 * 테스트 */
static void test_settings(void)
{
    struct kw_uart_config c = { 115200, 8, KW_UART_PARITY_NONE, 1, KW_UART_FLOW_NONE }, bad;
    static const uint32_t none[] = { 0, 4000000, 900 };                 /* 15 clocks per bit; more than 16 bits of divider
         * 비트당 15클록인 경우와 분주값이 16비트를 넘는 경우 */
    static const uint8_t parity[] = { KW_UART_PARITY_EVEN, KW_UART_PARITY_ODD, KW_UART_PARITY_NONE };
    static const uint32_t bits[] = { STM32_USART_CR1_M | STM32_USART_CR1_PCE,
                                     STM32_USART_CR1_M | STM32_USART_CR1_PCE | STM32_USART_CR1_PS, 0 };
    uint8_t b[4];
    uint32_t i;

    bad = c; bad.data_bits = 7;
    CHECK(kw_serial_configure(UART, &bad) == KW_ENOTSUP);
    bad = c; bad.flow = KW_UART_FLOW_RTSCTS;
    CHECK(kw_serial_configure(UART, &bad) == KW_ENOTSUP);
    for (i = 0; i < 3u; i++) {
        bad = c; bad.baud = none[i];
        CHECK(kw_serial_configure(UART, &bad) == KW_EINVAL);
    }
    CHECK(stm32_usart_model_reg(&m, STM32_USART_BRR) == 521u);
    c.baud = 3750000;                                                   /* 16 clocks per bit: the least divider
         * 비트당 16클록이 최소 분주값이다. */
    for (i = 0; i < 3u; i++) {
        c.parity = parity[i];
        c.stop_bits = (uint8_t)(2u - i / 2u);
        CHECK(kw_serial_configure(UART, &c) == KW_OK && stm32_usart_model_reg(&m, STM32_USART_BRR) == 16u);
        CHECK((stm32_usart_model_reg(&m, STM32_USART_CR1) & (STM32_USART_CR1_M | STM32_USART_CR1_PCE | STM32_USART_CR1_PS)) == bits[i]);
        CHECK(stm32_usart_model_reg(&m, STM32_USART_CR2) == (i < 2u ? STM32_USART_CR2_STOP_2 : 0u));
        CHECK(feed('p') == 1u && kw_serial_read(UART, b, 4, 1000) == 1 && b[0] == 'p');     /* without its parity bit
             * 패리티 비트를 제외한 값 */
    }
    CHECK((stm32_usart_model_reg(&m, STM32_USART_CR1) & STM32_USART_CR1_RXNEIE) == (RX > 0 ? STM32_USART_CR1_RXNEIE : 0u));
}

static void test_write(void)
{
    uint32_t i, round;

    for (i = 0; i < sizeof out; i++)
        out[i] = (uint8_t)(i * 7u + (i >> 8));
    for (round = 0; round < 3u; round++) {
        CHECK(kw_serial_write(UART, out + round, 300) == 300);
        CHECK(take_all(in, 300) == 300u && memcmp(in, out + round, 300) == 0);
    }
    for (i = 1; i <= 20u; i++)
        CHECK(kw_serial_write(UART, out, i) == (int)i && take_all(in, i) == i && memcmp(in, out, i) == 0);
    CHECK((stm32_usart_model_reg(&m, STM32_USART_CR1) & STM32_USART_CR1_TXEIE) == 0u);
}

static void set_baud(uint32_t baud)
{
    struct kw_uart_config c = { baud, 8, KW_UART_PARITY_NONE, 1, KW_UART_FLOW_NONE };

    CHECK(kw_serial_configure(UART, &c) == KW_OK);
}

/* "Empty" means that the shift register is, too: slow enough here for the test to look between.
 * "비어 있음"은 시프트 레지스터까지 비었다는 뜻이다. 테스트에서 중간 상태를 확인할 수 있도록 전송 속도를 충분히 낮춘다. */
static void test_flush(void)
{
    uint32_t i;

    set_baud(1200);                             /* 8.3 ms for a byte / 한 바이트에 8.3 ms */
    for (i = 1; i <= 3u; i++) {
        CHECK(kw_serial_write(UART, out, i) == (int)i && kw_serial_flush(UART, 1000) == KW_OK);
        CHECK(take(in, 20) == i);
    }
    CHECK(kw_serial_flush(UART, 0) == KW_OK);   /* nothing has been written since / 그 뒤로 아무것도 쓰지 않았다. */
    freeze(1);
    CHECK(kw_serial_write(UART, out, 2) == 2 && kw_serial_flush(UART, 20) == KW_ETIMEOUT);
    freeze(0);
    CHECK(kw_serial_flush(UART, 1000) == KW_OK && take(in, 20) == 2u);
    set_baud(3750000);
}

static uint32_t cb_n, cb_status, cb_sum;
static void on_byte(void *arg, uint8_t c, uint32_t status)
{
    (void)arg;
    cb_n++;
    cb_sum += c;
    cb_status |= status;
}

static int wait_bytes(uint32_t n)
{
    uint32_t i;

    for (i = 0; i < 2000u && __atomic_load_n(&cb_n, __ATOMIC_SEQ_CST) != n; i++)
        (void)kw_thread_sleep(1);
    return __atomic_load_n(&cb_n, __ATOMIC_SEQ_CST) == n;
}

static void test_receive(void)
{
    uint8_t b[4];
    uint32_t i;

    for (i = 0; i < 40u; i++) {
        CHECK(feed((uint8_t)(0x40u + i)) == 1u);
        CHECK(kw_serial_read(UART, b, 4, 1000) == 1 && b[0] == 0x40u + i);
    }
    CHECK(kw_serial_read(UART, b, 4, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_serial_set_rx_callback(UART, on_byte, NULL) == KW_OK);
    for (i = 0; i < 30u; i++) {
        (void)feed((uint8_t)i);
        while (__atomic_load_n(&cb_n, __ATOMIC_SEQ_CST) != i + 1u)
            (void)kw_thread_sleep(1);
    }
    CHECK(cb_sum == 435u && cb_status == 0u);
    CHECK(kw_serial_set_rx_callback(UART, NULL, NULL) == KW_OK);
}

/* The callback gets a byte that came while the receive interrupt was off.
 * 수신 인터럽트가 꺼진 동안 도착한 바이트를 콜백이 받는다. */
static void test_early_byte(void)
{
    uint32_t i, n;

    if (RX > 0)
        return;                                 /* the interrupt is on from the probe / probe 때부터 인터럽트가 켜져 있다. */
    for (i = 0; i < 20u; i++) {
        n = __atomic_load_n(&cb_n, __ATOMIC_SEQ_CST);
        CHECK(feed((uint8_t)i) == 1u);
        CHECK(kw_serial_set_rx_callback(UART, on_byte, NULL) == KW_OK);
        CHECK(wait_bytes(n + 1u));
        CHECK(feed((uint8_t)i) == 1u);          /* the buffer is free again, and requests come as usual
                                                 * 버퍼가 다시 비고 요청이 평소처럼 들어온다. */
        CHECK(wait_bytes(n + 2u));
        CHECK(kw_serial_set_rx_callback(UART, NULL, NULL) == KW_OK);
    }
    CHECK(cb_status == 0u && kw_irq_spurious == 0u);
}

static uint32_t overruns(void)
{
    struct kw_uart_stats st = { 0 };

    CHECK(kw_serial_get_stats(UART, &st) == KW_OK);
    return st.rx_overruns;
}

/* A byte that nobody has taken stays, and the next one is lost: the older one says so.
 * 아직 읽지 않은 바이트는 그대로 남고 다음 바이트는 유실된다. 유실은 앞선 바이트와 함께 보고된다. */
static void test_overrun(void)
{
    uint32_t key, before = overruns(), lost;
    uint8_t b[4];

    key = kw_irq_lock();                        /* with one core the handler waits; with several it may be in time
                                                 * 코어가 하나면 핸들러가 기다린다. 여러 개면 제때 실행될 수도 있다. */
    (void)feed('1');
    lost = feed('2') == 0u;
    kw_irq_unlock(key);
    CHECK(kw_serial_read(UART, b, 1, 1000) == 1 && b[0] == '1');
    CHECK(lost || (kw_serial_read(UART, b, 1, 1000) == 1 && b[0] == '2'));
    CHECK(overruns() == before + lost && (NCORES > 1 || lost));
}

/* The byte is lost between the two reads that take the one before it: ORE stands without a byte, and with the interrupt on it
 * is a request that only a read of DR ends. The next byte reports it.
 * 앞선 바이트를 가져오는 두 번의 읽기 사이에 다음 바이트가 유실된다. 수신 바이트 없이 ORE만 남는다. 인터럽트가 켜져 있으면
 * DR을 읽어야만 이 요청이 해제된다. 오버런은 다음 수신 바이트와 함께 보고된다. */
static void test_overrun_alone(void)
{
    uint32_t i, before = overruns();
    uint8_t b[4];

    for (i = 0; i < 20u; i++) {
        feed_late('L');
        CHECK(feed('1') == 1u && kw_serial_read(UART, b, 4, 1000) == 1 && b[0] == '1');
        (void)kw_thread_sleep(2);
        CHECK(kw_serial_read(UART, b, 4, KW_NO_WAIT) == KW_EAGAIN);
        CHECK((stm32_usart_model_reg(&m, STM32_USART_SR) & STM32_USART_SR_ORE) == 0u);
        CHECK(feed('2') == 1u && kw_serial_read(UART, b, 4, 1000) == 1 && b[0] == '2');
        CHECK(overruns() == before + i + 1u);
    }
}

static void test_damaged_bytes(void)
{
    static const struct { uint8_t byte, errors; uint32_t status; } t[] = {
        { 'f', STM32_USART_MODEL_FE, KW_UART_RX_FRAME }, { 0, STM32_USART_MODEL_FE, KW_UART_RX_BREAK },
        { 'p', STM32_USART_MODEL_PE, KW_UART_RX_PARITY }, { 0, 0, 0 },
    };
    uint32_t i;

    CHECK(kw_serial_set_rx_callback(UART, on_byte, NULL) == KW_OK);
    for (i = 0; i < 4u; i++) {
        cb_status = 0;
        __atomic_store_n(&cb_n, 0, __ATOMIC_SEQ_CST);
        CHECK(feed_bad(t[i].byte, t[i].errors) == 1u && wait_bytes(1) && cb_status == t[i].status);
    }
    CHECK(kw_serial_set_rx_callback(UART, NULL, NULL) == KW_OK);
}

/* Both directions on one line, far more often than the driver core takes "no work" (KW_IRQ_IDLE_LIMIT).
 * 인터럽트 라인 하나에서 송수신을 반복한다. 반복 횟수는 드라이버 코어가 "할 일 없음"을 허용하는 횟수(KW_IRQ_IDLE_LIMIT)보다
 * 훨씬 많다. */
static void test_both_directions(void)
{
    uint32_t i;

    cb_n = 0;
    CHECK(kw_serial_set_rx_callback(UART, on_byte, NULL) == KW_OK);
    for (i = 0; i < 600u; i++) {
        uint32_t key = kw_irq_lock();           /* one core: both requests are there when the handler comes
                                                 * 코어가 하나면 핸들러가 실행될 때 두 요청이 모두 들어와 있다. */
        int n = kw_serial_write(UART, out + i, 1);

        (void)feed((uint8_t)i);
        kw_irq_unlock(key);
        CHECK(n == 1 && wait_bytes(i + 1u));
    }
    CHECK(take_all(in, 600) == 600u && memcmp(in, out, 600) == 0 && kw_irq_spurious == 0u && cb_status == 0u);
    CHECK(kw_serial_set_rx_callback(UART, NULL, NULL) == KW_OK);
}

static void test_suspend(void)
{
    uint8_t b[4];

    CHECK(kw_serial_write(UART, out, 4) == 4 && kw_serial_flush(UART, 1000) == KW_OK);
    CHECK(kw_serial_write(UART, out, 2) == 2 && kw_pm_suspend() == KW_OK);
    CHECK(stm32_usart_model_reg(&m, STM32_USART_CR1) == 0u && kw_serial_write(UART, out, 1) == KW_ENODEV);
    CHECK(take_all(in, 4) == 4u);
    CHECK(TX > 0 || take(in, 4) == 2u);         /* a ring keeps what had no time to leave
                                                 * 미처 나가지 못한 바이트는 링 버퍼에 남는다. */
    CHECK(kw_pm_resume() == 0 && kw_serial_write(UART, "again", 5) == 5);
    CHECK(kw_serial_flush(UART, 1000) == KW_OK && take_all(in, 8) >= 5u);
    CHECK(feed('r') == 1u && kw_serial_read(UART, b, 1, 1000) == 1 && b[0] == 'r');
}

/* Suspend gives the last bytes the time that they need at this baud rate.
 * 일시 중단할 때 현재 보율로 마지막 바이트까지 보낼 시간을 준다. */
static void test_suspend_slow(void)
{
    set_baud(1200);                             /* 8.3 ms for a byte / 한 바이트에 8.3 ms */
    CHECK(kw_serial_write(UART, "yz", 2) == 2 && kw_pm_suspend() == KW_OK);
    CHECK((TX > 0 || take(in, 4) == 2u));
    CHECK(kw_pm_resume() == 0);
    set_baud(3750000);
}

static void test_no_violation(void)
{
    if (kw_sim_violations != 0u)
        printf("  last violation: %s\n", kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_settings)
    KW_TEST(test_write)
    KW_TEST(test_flush)
    KW_TEST(test_receive)
    KW_TEST(test_early_byte)
    KW_TEST(test_overrun)
    KW_TEST(test_overrun_alone)
    KW_TEST(test_damaged_bytes)
    KW_TEST(test_both_directions)
    KW_TEST(test_suspend)
    KW_TEST(test_suspend_slow)
    KW_TEST(test_no_violation)
KW_TESTS_END
