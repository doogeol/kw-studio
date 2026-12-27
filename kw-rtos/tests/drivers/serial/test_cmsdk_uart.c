/* Host test: the driver of the UART of Arm's CMSDK, with the serial class on the real kernel. The class itself is tested by
 * test_serial.c; here is what is particular to this block: buffers of one byte, requests that are events, two lines, no
 * bit for an empty shift register.
 * 실제 커널의 serial 클래스와 함께 Arm CMSDK UART 드라이버를 호스트에서 테스트한다. 클래스 자체는 test_serial.c에서 검사한다.
 * 여기서는 1바이트 버퍼, 이벤트 방식 요청, 라인 두 개, 시프트 레지스터가 비었음을 나타내는 비트가 없는 점 등 이 블록의 특징을
 * 검사한다. */
#include "kw_test_pool.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/drivers/serial.h>
#include <kw/kw_arch.h>
#include "kw_sim.h"
#include "kw_sim_bus.h"
#include "cmsdk_uart_model.h"
#include "serial/cmsdk_uart.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

#define UART (&kw_dev_uart0)
#define RX KW_CFG_SERIAL_RX_RING
#define TX KW_CFG_SERIAL_TX_RING

static struct cmsdk_uart_model m;
static uint8_t out[2000], in[2000];

/* ---- the far end, while the cores run -------------------------------------------------------------------
 * 코어 실행 중의 통신 상대편 */
struct far { uint8_t byte; uint8_t *buf; uint32_t n, r; int op; };

static void far_fn(void *arg)
{
    struct far *f = arg;

    if (f->op == 0)
        f->r = cmsdk_uart_model_feed(&m, f->byte);
    else if (f->op == 1)
        f->r = cmsdk_uart_model_take(&m, f->buf, f->n);
    else
        cmsdk_uart_model_freeze(&m, (int)f->n);
}
static uint32_t feed(uint8_t byte) { struct far f = { .byte = byte }; kw_sim_bus_call(far_fn, &f); return f.r; }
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
    static struct kw_sim_region r = { KW_DT_UART0_REG_BASE, 0x1000, &cmsdk_uart_model_ops, &m, "uart0" };
    struct kw_sim_model_cfg cfg = { .irq = { KW_DT_UART0_IRQ, KW_DT_UART0_IRQ_1 } };
    uint8_t b[8];

    kw_sim_bus_reset();
    cmsdk_uart_model_init(&m, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&r) == KW_OK);
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(KW_DT_CONSOLE));
    CHECK(cmsdk_uart_model_reg(&m, CMSDK_UART_BAUDDIV) == 217u);        /* 25 MHz / 115200 / 클록 분주비는 25 MHz / 115200 */
    CHECK(cmsdk_uart_model_reg(&m, CMSDK_UART_CTRL) ==
          (CMSDK_UART_CTRL_TXEN | CMSDK_UART_CTRL_RXEN | (RX > 0 ? CMSDK_UART_CTRL_RXIE : 0u)));
    kw_console_puts("boot\n");
    kw_sim_time_advance(1000);
    CHECK(cmsdk_uart_model_take(&m, b, 8) == 5u && memcmp(b, "boot\n", 5) == 0);
}

/* ---- tests --------------------------------------------------------------------------------------------------
 * 테스트 */
static void test_settings(void)
{
    struct kw_uart_config c = { 115200, 8, KW_UART_PARITY_NONE, 1, KW_UART_FLOW_NONE }, bad;
    static const uint32_t none[] = { 0, 2000000, 20 };                  /* 12.5 clocks per bit; more than 20 bits of divider
         * 비트당 12.5클록인 경우와 분주값이 20비트를 넘는 경우 */
    uint32_t i;

    bad = c; bad.data_bits = 7;
    CHECK(kw_serial_configure(UART, &bad) == KW_ENOTSUP);
    bad = c; bad.parity = KW_UART_PARITY_EVEN;
    CHECK(kw_serial_configure(UART, &bad) == KW_ENOTSUP);
    bad = c; bad.stop_bits = 2;
    CHECK(kw_serial_configure(UART, &bad) == KW_ENOTSUP);
    bad = c; bad.flow = KW_UART_FLOW_RTSCTS;
    CHECK(kw_serial_configure(UART, &bad) == KW_ENOTSUP);
    for (i = 0; i < 3u; i++) {
        bad = c; bad.baud = none[i];
        CHECK(kw_serial_configure(UART, &bad) == KW_EINVAL);
    }
    c.baud = 1562500;                                                   /* 16 clocks per bit: the least divider
         * 비트당 16클록이 최소 분주값이다. */
    CHECK(kw_serial_configure(UART, &c) == KW_OK && cmsdk_uart_model_reg(&m, CMSDK_UART_BAUDDIV) == 16u);
    CHECK((cmsdk_uart_model_reg(&m, CMSDK_UART_CTRL) & CMSDK_UART_CTRL_RXIE) == (RX > 0 ? CMSDK_UART_CTRL_RXIE : 0u));
}

/* A free buffer raises no request: the first byte has to start the others.
 * 빈 버퍼에서는 요청이 발생하지 않는다. 첫 바이트가 나머지 전송을 시작해야 한다. */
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
    CHECK((cmsdk_uart_model_reg(&m, CMSDK_UART_CTRL) & CMSDK_UART_CTRL_TXIE) == 0u);
}

static void set_baud(uint32_t baud)
{
    struct kw_uart_config c = { baud, 8, KW_UART_PARITY_NONE, 1, KW_UART_FLOW_NONE };

    CHECK(kw_serial_configure(UART, &c) == KW_OK);
}

/* "Empty" means that the shift register is, too, although no bit shows it: slow enough here for the test to look between.
 * 빈 상태는 이를 표시하는 비트가 없더라도 시프트 레지스터까지 비었다는 뜻이다. 여기서는 테스트가 중간 상태를 살펴볼 수 있을
 * 정도로 느리다. */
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
    set_baud(1562500);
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

/* A byte that came while the receive interrupt was off has raised no request: the callback gets it all the same.
 * 수신 인터럽트가 꺼진 동안 들어온 바이트는 요청을 발생시키지 않았지만 콜백이 정상적으로 가져간다. */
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

/* A byte that nobody has taken is replaced by the next one, which says so.
 * 아무도 가져가지 않은 바이트를 다음 바이트가 덮어쓰며 그 사실이 표시된다. */
static void test_overrun(void)
{
    struct kw_uart_stats before, after;
    uint8_t b[4];
    uint32_t key;

    CHECK(kw_serial_get_stats(UART, &before) == KW_OK);
    key = kw_irq_lock();                        /* with one core the handler waits; with several it may be in time
                                                 * 코어가 하나면 핸들러가 기다린다. 여러 개면 제때 실행될 수도 있다. */
    (void)feed('1');
    (void)feed('2');
    kw_irq_unlock(key);
    CHECK(kw_serial_read(UART, b, 1, 1000) == 1);
    if (b[0] == '1')
        CHECK(kw_serial_read(UART, b, 1, 1000) == 1 && b[0] == '2');
    CHECK(kw_serial_get_stats(UART, &after) == KW_OK && after.rx_overruns - before.rx_overruns <= 1u);
    if (NCORES == 1)
        CHECK(b[0] == '2' && after.rx_overruns == before.rx_overruns + 1u);
}

/* Both requests at once, far more often than the driver core takes "no work" on a line (KW_IRQ_IDLE_LIMIT): the handler of the
 * first line serves both, so the other line comes in vain every time.
 * 두 요청을 동시에 발생시킨다. 드라이버 코어가 라인에서 처리할 일이 없는 경우를 허용하는 횟수(KW_IRQ_IDLE_LIMIT)보다 훨씬 많이
 * 반복한다. 첫 라인의 핸들러가 둘 다 처리하므로 나머지 라인은 매번 처리할 일 없이 들어온다. */
static void test_both_directions(void)
{
    uint32_t i, sent = 0;
    int n;

    cb_n = 0;
    CHECK(kw_serial_set_rx_callback(UART, on_byte, NULL) == KW_OK);
    for (i = 0; i < 600u; i++) {
        uint32_t key = kw_irq_lock();           /* one core: both requests are there when the handler comes
                                                 * 코어가 하나면 핸들러가 실행될 때 두 요청이 모두 들어와 있다. */

        n = kw_serial_write(UART, out + i, 1);
        (void)feed((uint8_t)i);
        if (TX > 0)
            kw_sim_irq_raise(KW_DT_UART0_IRQ_1);        /* an NVIC remembers a line that has gone down again
                                                         * NVIC는 다시 내려간 라인도 기억한다. */
        kw_irq_unlock(key);
        CHECK(n == 1);
        sent++;
        while (__atomic_load_n(&cb_n, __ATOMIC_SEQ_CST) != i + 1u)
            (void)kw_thread_sleep(1);
    }
    CHECK(take_all(in, sent) == sent && kw_irq_spurious == 0u && cb_status == 0u);
    CHECK(kw_serial_set_rx_callback(UART, NULL, NULL) == KW_OK);
}

static void test_suspend(void)
{
    uint8_t b[4];

    CHECK(kw_serial_write(UART, out, 4) == 4 && kw_serial_flush(UART, 1000) == KW_OK);
    CHECK(kw_serial_write(UART, out, 2) == 2 && kw_pm_suspend() == KW_OK);
    CHECK(cmsdk_uart_model_reg(&m, CMSDK_UART_CTRL) == 0u && kw_serial_write(UART, out, 1) == KW_ENODEV);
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
    set_baud(50);                               /* 200 ms for a byte / 한 바이트에 200 ms */
    CHECK(kw_serial_write(UART, "z", 1) == 1 && kw_pm_suspend() == KW_OK);
    CHECK(take(in, 4) == 1u && in[0] == 'z');
    CHECK(kw_pm_resume() == 0);
    set_baud(1562500);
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
    KW_TEST(test_both_directions)
    KW_TEST(test_suspend)
    KW_TEST(test_suspend_slow)
    KW_TEST(test_no_violation)
KW_TESTS_END
