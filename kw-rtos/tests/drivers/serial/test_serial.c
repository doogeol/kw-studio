/* Host test: the serial class, the console and the driver of the model UART on the real kernel. One source for every size
 * of the two rings; what needs a ring, or its absence, is inside an #if.
 *
 * Ports: uart0 is the console, uart1 is fast and has flow control, uart2 is never probed, uart3 fails in probe(), puart0
 * has a driver without interrupt operations. The models refuse an access while the clock of their block is off, a byte
 * taken from an empty FIFO and one put into a full one; the last test asks for 0 violations.
 * 실제 커널에서 serial 클래스와 콘솔, 모델 UART 드라이버를 호스트로 테스트한다. 두 링 버퍼의 모든 크기에 같은 소스를 쓴다. 링
 * 버퍼가 필요하거나 없어야 하는 부분은 #if로 감싼다. uart0은 콘솔이고 uart1은 고속이며 흐름 제어를 지원한다. uart2는 probe하지
 * 않고 uart3은 probe()에서 실패한다. puart0의 드라이버에는 인터럽트 연산이 없다. 모델은 블록 클록이 꺼졌을 때의 접근과 빈
 * FIFO에서 바이트 읽기, 가득 찬 FIFO에 바이트 쓰기를 거부한다. 마지막 테스트에서 위반 횟수가 0인지 검사한다. */
#include "serial_bench.h"

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

#define UART0   (&kw_dev_uart0)
#define UART1   (&kw_dev_uart1)
#define PUART0  (&kw_dev_puart0)
#define PORT(d) ((struct kw_serial_port *)(d)->data)

static struct xuart_model m0, m1, m2, m3, mp;
static uint8_t buf[70000];

static uint32_t cores;                  /* NCORES, for the compiler a variable / 컴파일러가 변수로 보는 NCORES */
#define LAST KW_CORE(cores - 1u)

/* ---- the interrupt line of uart1 can come late -----------------------------------------------------------
 * uart1의 인터럽트 라인은 늦게 올라갈 수 있다. */
static struct kw_sim_env late_env;
static uint32_t late, late_left;        /* the model must ask `late` times before its line goes high; under the bus
                                         * 버스 내부에서 모델이 late번 요청해야 라인이 High로 바뀐다. */
static int late_level;

static void late_irq_set(void *host, uint32_t line, int level)
{
    if (level != 0 && !late_level && line == KW_DT_UART1_IRQ && late_left != 0u) {
        late_left--;
        return;
    }
    if (level == 0 && line == KW_DT_UART1_IRQ)
        late_left = late;
    if (line == KW_DT_UART1_IRQ)
        late_level = level;
    kw_sim_host_env.irq_set(host, line, level);
}

static void late_set(void *arg) { late = late_left = *(const uint32_t *)arg; }
static void irq_late(uint32_t n) { kw_sim_bus_call(late_set, &n); }

/* ---- watching the registers -------------------------------------------------------------------------------
 * 레지스터 관찰 */
static uint32_t noisy;                  /* 1: the hook device interrupts after every register access of a thread
                                         * 1이면 스레드가 레지스터에 접근할 때마다 훅 장치가 인터럽트를 발생시킨다. */
static uint32_t stand_armed, standing;  /* the handler of uart1 is held behind its first register access
                                         * uart1 핸들러를 첫 레지스터 접근 뒤에 멈춰 둔다. */
static uint32_t stand_end;

static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t val, int is_write)
{
    uint32_t i;

    (void)arg; (void)width; (void)val;
    if (!kw_is_in_isr()) {
        if (value(&noisy) != 0u)
            kw_sim_irq_raise(KW_DT_HOOK_IRQ);
        return;
    }
    if (value(&stand_armed) != 0u && addr == KW_DT_UART1_REG_BASE + XUART_CTRL && !is_write) {
        set(&stand_armed, 0);
        set(&standing, 1);
        for (i = 0; i < 1000u && value(&stand_end) == 0u; i++)
            usleep(200);
        set(&standing, 2);
    }
}

/* ---- boot ---------------------------------------------------------------------------------------------------
 * 부팅 */
static uint32_t boot_take(struct xuart_model *m, uint8_t *b, uint32_t max)
{
    kw_sim_time_advance(20000);
    return xuart_model_take(m, b, max);
}

static void console_use(void)           /* every call of the console / 콘솔을 호출할 때마다 */
{
    kw_console_putc('x');
    kw_console_write("yz", 2);
    kw_console_puts("...");
    kw_console_fault_putc(NULL, '!');
    kw_console_fault_end();
}

void kw_test_boot(void)
{
    static struct kw_sim_region r[5];
    struct kw_uart_config c;
    uint64_t before;
    uint32_t i;

    cores = NCORES;
    kw_sim_bus_reset();
    late_env = kw_sim_host_env;
    late_env.irq_set = late_irq_set;
    place(&m0, &r[0], &late_env, KW_DT_UART0_REG_BASE, (struct kw_sim_model_cfg){ .irq = { KW_DT_UART0_IRQ }, .param = { 16, 0, 0 },
          .link = { &uclk_on } }, "uart0");
    place(&m1, &r[1], &late_env, KW_DT_UART1_REG_BASE, (struct kw_sim_model_cfg){ .irq = { KW_DT_UART1_IRQ }, .param = { 16, 0, 1 },
          .link = { &uclk_on } }, "uart1");
    place(&m2, &r[2], &late_env, KW_DT_UART2_REG_BASE, (struct kw_sim_model_cfg){ .irq = { KW_DT_UART2_IRQ }, .param = { 16, 0, 2 },
          .link = { &uclk_on } }, "uart2");
    place(&m3, &r[3], &late_env, KW_DT_UART3_REG_BASE, (struct kw_sim_model_cfg){ .irq = { KW_DT_UART3_IRQ }, .param = { 16, 0, 3 },
          .link = { &uclk_on } }, "uart3");
    place(&mp, &r[4], &late_env, KW_DT_PUART0_REG_BASE, (struct kw_sim_model_cfg){ .irq = { 40 } }, "puart0");

    /* The console before its probe: silent, and nothing touches the hardware.
     * probe 전의 콘솔은 조용하고 하드웨어에 전혀 접근하지 않는다. */
    before = kw_sim_access_count();
    console_use();
    CHECK(kw_sim_access_count() == before && PORT(UART0)->panic == 0);
    CHECK(kw_serial_write(KW_DT_CONSOLE, "x", 1) == KW_ENODEV && kw_serial_read(KW_DT_CONSOLE, buf, 1, KW_NO_WAIT) == KW_ENODEV);
    CHECK(kw_sim_access_count() == before);

    /* It is an early device: here nothing schedules yet.
     * 초기 단계에 준비되는 장치다. 여기서는 아직 스케줄링을 하지 않는다. */
    CHECK(kw_dev_init(0) == 0 && kw_dev_is_ready(KW_DT_CONSOLE) && !kw_dev_is_ready(UART1));
    CHECK(xuart_model_reg(&m0, XUART_BAUDDIV) == 69 && xuart_model_baud(&m0) == 115942);        /* 0.6 % off 115200
         * 115200에서 0.6 % 벗어난다. */
    CHECK(xuart_model_reg(&m0, XUART_CTRL) == (XUART_CTRL_EN | XUART_CTRL_BITS | (RX > 0 ? XUART_CTRL_RXIE : 0u)));
    kw_console_write("hello\n", 6);
    CHECK(boot_take(&m0, buf, sizeof buf) == 6 && memcmp(buf, "\x68\x65\x6c\x6c\x6f\x0a", 6) == 0);
    kw_console_putc('a');
    kw_console_puts("bcd");
    CHECK((xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_TXIE) == 0u);
    CHECK(boot_take(&m0, buf, sizeof buf) == 4 && memcmp(buf, "abcd", 4) == 0);

    /* Longer than FIFO and ring together: a caller that cannot wait empties the ring itself, in order.
     * FIFO와 링 버퍼를 합친 것보다 길다. 기다릴 수 없는 호출자는 직접 순서대로 링 버퍼를 비운다. */
    for (i = 0; i < 200u; i++)
        buf[i] = (uint8_t)i;
    CHECK(kw_serial_write(KW_DT_CONSOLE, buf, 200) == 200);
    CHECK(boot_take(&m0, buf + 1000, 1000) == 200 && memcmp(buf, buf + 1000, 200) == 0);
    CHECK(kw_serial_write_atomic(KW_DT_CONSOLE, "line", 4) == 4);
    CHECK(boot_take(&m0, buf, 10) == (TX >= 4 ? 0u : 4u));  /* a ring keeps it until the interrupts are on
                                                             * 인터럽트가 켜질 때까지 링 버퍼에 보관한다. */
    CHECK(xuart_model_feed(&m0, (const uint8_t *)"key", 3) == 3);
    kw_sim_time_advance(10);
#if RX == 0
    CHECK(kw_serial_read(KW_DT_CONSOLE, buf, 16, KW_NO_WAIT) == 3 && memcmp(buf, "key", 3) == 0);
    CHECK(kw_serial_read(KW_DT_CONSOLE, buf, 16, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_serial_read(KW_DT_CONSOLE, buf, 16, 5) == KW_EISR);
#endif
    CHECK(kw_serial_get_config(KW_DT_CONSOLE, &c) == KW_OK && c.baud == 115200 && c.data_bits == 8 && c.parity == 0 &&
          c.stop_bits == 1 && c.flow == 0);
}

static void test_devices(void)
{
    kw_sim_watch(watch, NULL);
#if TX >= 4
    CHECK(take_all(&m0, buf, 4) == 4u && memcmp(buf, "line", 4) == 0);
#endif
#if RX > 0
    CHECK(kw_serial_read(UART0, buf, 16, 100) == 3 && memcmp(buf, "key", 3) == 0);      /* fed at boot, before the first read
         * 부팅 중 첫 읽기 전에 넣었다. */
#endif
    CHECK(kw_dev_init(1) == 2);                             /* badclk and uart3 / badclk와 uart3 장치 */
    CHECK(kw_dev_is_ready(UART1) && kw_dev_is_ready(PUART0) && kw_dev_state(&kw_dev_uart2) == KW_DEV_FAILED);
    CHECK(kw_dev_state(&kw_dev_uart3) == KW_DEV_FAILED && kw_dev_error(&kw_dev_uart3) == KW_EINVAL);
    CHECK(uclk_on == 3u);                                   /* the failed probe has given its clock back
                                                             * 실패한 probe가 클록을 반납했다. */
    CHECK((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_FLOW) != 0u);
}

/* ---- settings ------------------------------------------------------------------------------------------------
 * 설정 */
static void test_settings(void)
{
    struct kw_uart_config c = { .baud = 57600, .data_bits = 7, .parity = KW_UART_PARITY_ODD, .stop_bits = 2 }, d;
    static const struct kw_uart_config eight = { .baud = 115200, .data_bits = 8, .stop_bits = 1 };
    struct kw_uart_stats st;

    CHECK(kw_serial_configure(UART0, &c) == KW_OK);
    CHECK(xuart_model_reg(&m0, XUART_BAUDDIV) == 139);
    CHECK((xuart_model_reg(&m0, XUART_CTRL) & ~(XUART_CTRL_RXIE | XUART_CTRL_TXIE)) ==
          (XUART_CTRL_EN | XUART_CTRL_PAREN | XUART_CTRL_PARODD | XUART_CTRL_STOP2 | KW_FIELD_PREP(XUART_CTRL_BITS, 2u)));
    CHECK(kw_serial_get_config(UART0, &d) == KW_OK && memcmp(&c, &d, sizeof c) == 0);
    c.parity = KW_UART_PARITY_EVEN;
    CHECK(kw_serial_configure(UART0, &c) == KW_OK && (xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_PARODD) == 0u);

    uclk_hz[0] = 1000000u;
    c = eight;
    c.baud = 1000000;
    CHECK(kw_serial_configure(UART0, &c) == KW_OK && xuart_model_reg(&m0, XUART_BAUDDIV) == 1);
    c.baud = 3000000;
    CHECK(kw_serial_configure(UART0, &c) == KW_EINVAL);
    c.baud = 650000;
    CHECK(kw_serial_configure(UART0, &c) == KW_EINVAL);     /* divider 2: 500000, far off
                                                             * 분주값 2이면 500000으로 차이가 크다. */
    {                                                       /* divider 10, 100000 bits per second: the limit of 3 %
                                                             * 분주값 10이면 초당 100000비트로 오차 한계인 3 %다. */
        static const struct { uint32_t baud; int r; } rate[4] = {
            { 97000, KW_EINVAL }, { 97100, KW_OK }, { 103000, KW_OK }, { 103200, KW_EINVAL }
        };
        uint32_t i;

        for (i = 0; i < 4u; i++) {
            c.baud = rate[i].baud;
            CHECK(kw_serial_configure(UART0, &c) == rate[i].r);
        }
        CHECK(xuart_model_reg(&m0, XUART_BAUDDIV) == 10);
    }
    c.baud = 0;
    CHECK(kw_serial_configure(UART0, &c) == KW_EINVAL);
    c.baud = 1;                                             /* divider 1000000 fits 20 bits
                                                             * 분주값 1000000은 20비트에 들어간다. */
    CHECK(kw_serial_configure(UART0, &c) == KW_OK);
    uclk_hz[0] = 8000000u;
    CHECK(kw_serial_configure(UART0, &c) == KW_EINVAL);     /* 8000000 does not / 8000000은 들어가지 않는다. */
    c = eight;
    c.data_bits = 9;
    CHECK(kw_serial_configure(UART0, &c) == KW_ENOTSUP);
    c.data_bits = 4;
    CHECK(kw_serial_configure(UART0, &c) == KW_ENOTSUP);
    c = eight;
    c.stop_bits = 3;
    CHECK(kw_serial_configure(UART0, &c) == KW_ENOTSUP);
    CHECK(kw_serial_get_config(UART0, &d) == KW_OK && d.baud == 1);         /* a refused setting changes nothing
         * 거부된 설정은 아무것도 바꾸지 않는다. */
    CHECK(kw_serial_configure(UART0, &eight) == KW_OK && xuart_model_reg(&m0, XUART_BAUDDIV) == 69);
    CHECK((xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_RXIE) == (RX > 0 ? XUART_CTRL_RXIE : 0u));
    CHECK(kw_serial_get_stats(UART0, &st) == KW_OK && st.rx_overruns == 0 && st.rx_dropped == 0 && st.rx_errors == 0);
}

/* ---- a port that is not ready ----------------------------------------------------------------------------------
 * 준비되지 않은 포트 */
static const struct kw_device *dead;

static void dead_worker(void *arg)
{
    static const struct kw_uart_config c = { .baud = 9600, .data_bits = 8, .stop_bits = 1 };
    uint32_t i, bad = 0;

    (void)arg;
    for (i = 0; i < 2000u; i++) {
        uint8_t b;

        bad += kw_serial_configure(dead, &c) != KW_ENODEV;
        bad += kw_serial_flush(dead, 1) != KW_ENODEV;
        bad += kw_serial_read(dead, &b, 1, i % 2u ? KW_FOREVER : KW_NO_WAIT) != KW_ENODEV;
        bad += kw_serial_write(dead, "x", 1) != KW_ENODEV || kw_serial_write_atomic(dead, "x", 1) != KW_ENODEV;
        bad += kw_serial_write_polled(dead, "x", 1) != 0u;
    }
    CHECK(bad == 0u);
    (void)kw_sem_give(&done);
}

static void test_not_ready(void)
{
    static const struct kw_device *const ports[2] = { &kw_dev_uart2, &kw_dev_uart3 };
    struct kw_uart_config c;
    struct kw_uart_stats st;
    uint64_t before = kw_sim_access_count();
    int i;

    for (i = 0; i < 2; i++) {
        dead = ports[i];
        CHECK(kw_serial_get_config(dead, &c) == KW_ENODEV && kw_serial_get_stats(dead, &st) == KW_ENODEV);
        CHECK(kw_serial_set_rx_callback(dead, NULL, NULL) == KW_ENODEV && kw_serial_rx_avail(dead) == 0u);
        spawn("dead", dead_worker, NULL, 12, KW_AFFINITY_ANY);
        spawn("dead", dead_worker, NULL, 12, KW_AFFINITY_ANY);
        wait_done(2);
#if TX > 0
        CHECK(i == 1 || PORT(dead)->tx_lock.waitq.next == NULL);    /* never touched / 접근한 적이 없다. */
#endif
    }
    CHECK(kw_sim_access_count() == before);
}

/* ---- receive ----------------------------------------------------------------------------------------------------
 * 수신 */
static void test_read(void)
{
    kw_tick_t t0 = kw_tick_get();

    CHECK(kw_serial_read(UART0, buf, 0, KW_NO_WAIT) == KW_EINVAL);
    CHECK(kw_serial_read(UART0, buf, 16, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_serial_read(UART0, buf, 16, 3) == KW_ETIMEOUT && kw_tick_get() - t0 >= 3u);
    CHECK(feed(&m0, "12345", 5) == 5);
    CHECK(kw_serial_read(UART0, buf, 16, 100) >= 1);
    while (kw_serial_read(UART0, buf, 16, 3) > 0) { }
    /* More than one hold of the lock in one call.
     * 한 번의 호출에서 잠금을 여러 번 획득한다. */
    CHECK(feed(&m0, "0123456789ABCDEF", 16) == 16);
    UNTIL(RX == 0 || kw_serial_rx_avail(UART0) == (RX < 16 ? RX : 16u));
#if RX == 0 || RX >= 16
    CHECK(kw_serial_read(UART0, buf, 7, KW_NO_WAIT) == 7 && memcmp(buf, "0123456", 7) == 0);
    CHECK(kw_serial_read(UART0, buf, 100, KW_NO_WAIT) == 9 && memcmp(buf, "789ABCDEF", 9) == 0);
#endif
    while (kw_serial_read(UART0, buf, 16, 3) > 0) { }
}

#if RX >= 64
static int reader_result;

static void one_reader(void *arg)
{
    reader_result = kw_serial_read(UART0, arg, 16, KW_FOREVER);
    (void)kw_sem_give(&done);
}

static void test_read_blocks(void)
{
    uint8_t b[16];
    kw_thread_t *t = spawn("reader", one_reader, b, 12, KW_AFFINITY_ANY);
    uint32_t i;

    UNTIL(kw_thread_state(t) == KW_THREAD_BLOCKED);
    CHECK(feed(&m0, "Z", 1) == 1);
    wait_done(1);
    CHECK(reader_result == 1 && b[0] == 'Z' && room(&m0) == 16u);

    /* A reader that is killed leaves nothing behind.
     * 강제로 종료된 읽기 스레드는 아무것도 남기지 않는다. */
    t = spawn("victim", one_reader, b, 12, KW_AFFINITY_ANY);
    UNTIL(kw_thread_state(t) == KW_THREAD_BLOCKED);
    CHECK(kw_thread_abort(t) == KW_OK && kw_thread_join(t, 1000) == KW_OK);
    CHECK((xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_RXIE) != 0u);
    for (i = 0; i < 40u; i++) {
        uint8_t c = (uint8_t)i, got;

        CHECK(feed(&m0, &c, 1) == 1 && kw_serial_read(UART0, &got, 1, 1000) == 1 && got == c);
        CHECK(PORT(UART0)->rx_sem.count <= 1u);
    }
}

/* 300 bytes in bursts of 16: with a reader all arrive, without one the ring keeps the first 64.
 * 300바이트를 16바이트씩 몰아서 보낸다. 읽는 쪽이 있으면 전부 도착하고 없으면 링 버퍼에 처음 64바이트가 남는다. */
static void test_ring_fills(void)
{
    struct kw_uart_stats st;
    uint8_t b[300], in[300];
    uint32_t i, n = 0;
    int r;

    for (i = 0; i < sizeof in; i++)
        in[i] = (uint8_t)(i * 7u);
    for (i = 0; i < sizeof in; i += 16u) {
        uint32_t len = sizeof in - i < 16u ? (uint32_t)sizeof in - i : 16u;

        UNTIL(room(&m0) == 16u);
        CHECK(feed(&m0, in + i, len) == len);
        while (n < i + len && (r = kw_serial_read(UART0, b + n, sizeof b - n, 1000)) > 0)
            n += (uint32_t)r;
    }
    CHECK(n == 300u && memcmp(b, in, 300) == 0);
    CHECK(kw_serial_get_stats(UART0, &st) == KW_OK && st.rx_dropped == 0);
    for (i = 0; i < sizeof in; i += 16u) {
        uint32_t len = sizeof in - i < 16u ? (uint32_t)sizeof in - i : 16u;

        UNTIL(room(&m0) == 16u);
        CHECK(feed(&m0, in + i, len) == len);
    }
    UNTIL(room(&m0) == 16u && PORT(UART0)->rx_dropped == 236);
    CHECK(kw_serial_rx_avail(UART0) == 64u);
    CHECK(kw_serial_read(UART0, b, sizeof b, KW_NO_WAIT) == 64 && memcmp(b, in, 64) == 0);
    CHECK(kw_serial_get_stats(UART0, &st) == KW_OK && st.rx_dropped == 236 && st.rx_overruns == 0);
}
#endif

#if RX >= 16
/* One burst for two readers that take one byte each and do not come back: neither sleeps on while the ring holds a byte.
 * 한 바이트씩만 가져가고 돌아오지 않는 두 읽기 스레드에 데이터를 한 번에 보낸다. 링 버퍼에 바이트가 남았는데도 계속 자는
 * 스레드가 없어야 한다. */
static int one_byte_r[2];

static void one_byte(void *arg)
{
    uint8_t b;

    *(int *)arg = kw_serial_read(UART1, &b, 1, 300);
    (void)kw_sem_give(&done);
}

static void test_burst_for_two(void)
{
    uint32_t round;

    while (kw_serial_read(UART1, buf, 16, 3) > 0) { }
    for (round = 0; round < 4u; round++) {
        kw_thread_t *a = spawn("reader", one_byte, &one_byte_r[0], 9, KW_AFFINITY_ANY);
        kw_thread_t *b = spawn("reader", one_byte, &one_byte_r[1], round % 2u ? 10 : 9, KW_AFFINITY_ANY);

        UNTIL(kw_thread_state(a) == KW_THREAD_BLOCKED && kw_thread_state(b) == KW_THREAD_BLOCKED);
        CHECK(feed(&m1, "ABCDE", 5) == 5);
        wait_done(2);
        CHECK(one_byte_r[0] == 1 && one_byte_r[1] == 1);
        CHECK(kw_serial_read(UART1, buf, 16, KW_NO_WAIT) == 3 && memcmp(buf, "CDE", 3) == 0);
    }
}
#endif

/* Bursts of 1 to 3 bytes against one or two readers that wait for ever, the interrupt line up to 8 accesses late.
 * 무기한 기다리는 읽기 스레드 한두 개에 한 번에 1~3바이트씩 보낸다. 인터럽트 라인은 최대 8회 접근만큼 늦어진다. */
#define STRESS_BYTES (1000000u / NCORES)     /* a run with several simulated cores takes longer
                                              * 코어를 여러 개 모의하면 실행 시간이 더 걸린다. */
static uint32_t got_total, seen[256], order_errors, stress_readers;

static void stress_reader(void *arg)
{
    const struct kw_device *dev = arg;
    uint32_t want = value(&stress_readers) == 1u, next = 0;     /* alone it can check the order
                                                                 * 혼자일 때는 순서를 검사할 수 있다. */
    uint8_t b[40];

    for (;;) {
        int i, r = kw_serial_read(dev, b, sizeof b, KW_FOREVER);

        if (r <= 0) {
            CHECK(r == KW_EINVAL);                              /* the end: a callback was installed
                                                                 * 끝에는 콜백이 등록되어 있다. */
            break;
        }
        for (i = 0; i < r; i++) {
            (void)add(&seen[b[i]], 1);
            if (want && b[i] != (uint8_t)next++)
                (void)add(&order_errors, 1);
        }
        (void)add(&got_total, (uint32_t)r);
    }
    (void)kw_sem_give(&done);
}

static void nothing(void *arg, uint8_t c, uint32_t status) { (void)arg; (void)c; (void)status; }

static void stress(const struct kw_device *dev, struct xuart_model *m, uint32_t readers, uint32_t total, uint32_t lag)
{
    /* What is kept while nobody reads. Not the sum: the handler moves the FIFO on, also into a full ring.
     * 아무도 읽지 않을 때 보관되는 양이다. 링 버퍼가 가득 차도 핸들러가 FIFO에서 계속 꺼내므로 두 용량의 합과 다르다. */
    uint32_t cap = RX > 0 && dev != PUART0 ? RX : 16u;
    uint32_t fed = 0, i, stuck = 0, last = 0, bad = 0;
    kw_thread_t *t[2];
    kw_tick_t when = kw_tick_get();

    got_total = order_errors = 0;
    memset(seen, 0, sizeof seen);
    set(&stress_readers, readers);
    for (i = 0; i < readers; i++)
        t[i] = spawn("reader", stress_reader, (void *)(uintptr_t)dev, 9, KW_AFFINITY_ANY);
    while (fed < total && bad == 0u) {
        uint8_t b[3] = { (uint8_t)fed, (uint8_t)(fed + 1u), (uint8_t)(fed + 2u) };
        uint32_t n = 1u + fed % 3u;

        if (n > total - fed)
            n = total - fed;
        if (lag != 0u && fed % 64u < 3u)
            irq_late(fed / 64u % (lag + 1u));
        while (fed + n - value(&got_total) > cap || room(m) < n) {
            uint32_t g = value(&got_total);

            if (g != last) {
                last = g;
                when = kw_tick_get();
            } else if (kw_tick_get() - when > 5000u) {          /* bytes wait and nobody comes: a lost wake-up
                                                                 * 바이트가 대기 중인데 아무도 오지 않는다. 깨우기 신호를
                                                                 * 놓쳤다. */
                bad = 1;
                break;
            }
            kw_thread_yield();
            if (++stuck % 256u == 0u)
                (void)kw_thread_sleep(1);
        }
        if (bad == 0u)
            CHECK(feed(m, b, n) == n);
        fed += n;
    }
    irq_late(0);
    CHECK(bad == 0u);
    if (bad != 0u)
        return;                                                 /* somebody waits for ever: nothing more to learn
                                                                 * 누군가 무기한 기다려 더 확인할 것이 없다. */
    UNTIL(value(&got_total) == total);
    CHECK(order_errors == 0u);
    for (i = 0; i < 256u; i++)
        bad += seen[i] != total / 256u + (i < total % 256u);
    CHECK(bad == 0u);                                           /* every byte exactly once
                                                                 * 각 바이트를 정확히 한 번씩 처리한다. */
    if (dev != PUART0) {                                        /* the end of the readers / 읽기 스레드 종료 */
        CHECK(kw_serial_set_rx_callback(dev, nothing, NULL) == KW_OK);
        wait_done((int)readers);
        CHECK(kw_serial_set_rx_callback(dev, NULL, NULL) == KW_OK);
    } else {
        for (i = 0; i < readers; i++)
            CHECK(kw_thread_abort(t[i]) == KW_OK && kw_thread_join(t[i], 1000) == KW_OK);
    }
}

static void test_rx_stress(void)
{
#if RX >= 64
    /* On the interrupt core this thread is interrupted by every burst it feeds; elsewhere the handler comes when it comes.
     * 이 스레드가 인터럽트 코어에서 실행되면 데이터를 몰아서 넣을 때마다 인터럽트에 선점된다. 다른 코어에서는 핸들러가 언제
     * 실행될지 모른다. */
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(KW_CFG_IRQ_CORE)) == KW_OK);
    stress(UART1, &m1, 1, STRESS_BYTES, 8);
    stress(UART1, &m1, 2, STRESS_BYTES / 4u, 8);
    CHECK(kw_thread_set_affinity(kw_thread_self(), LAST) == KW_OK);
    stress(UART1, &m1, 2, STRESS_BYTES / 40u, 8);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
#else
    stress(UART1, &m1, 1, 3000, 0);                 /* the FIFO is looked at once per tick / 틱마다 FIFO를 한 번 확인한다. */
    stress(UART1, &m1, 2, 1000, 0);
#endif
    stress(PUART0, &mp, 2, 1000, 0);
}

static void test_rx_errors(void)
{
    struct kw_uart_stats st, s0;
    uint8_t b[32];

    while (kw_serial_read(UART0, buf, 16, 3) > 0) { }
    CHECK(kw_serial_get_stats(UART0, &s0) == KW_OK);
    CHECK(feed_err(&m0, 0x41, KW_UART_RX_FRAME) == 1);
    CHECK(kw_serial_read(UART0, b, 16, 5) == KW_ETIMEOUT);
    CHECK(feed_err(&m0, 0, KW_UART_RX_BREAK) == 1);
    CHECK(kw_serial_read(UART0, b, 16, 5) == KW_ETIMEOUT);
    CHECK(kw_serial_get_stats(UART0, &st) == KW_OK && st.rx_errors - s0.rx_errors == 2);
    /* A damaged byte in front of good ones, all there at once: the call finds the good ones.
     * 손상된 바이트 뒤에 정상 바이트들이 한꺼번에 들어 있다. 호출이 정상 바이트를 찾아낸다. */
    CHECK(kw_serial_configure(UART0, &(struct kw_uart_config){ .baud = 115200, .data_bits = 8, .stop_bits = 1 }) == KW_OK);
    {
        kw_key_t key = kw_arch_irq_save();

        CHECK(feed_err(&m0, 0x7F, KW_UART_RX_PARITY) == 1 && feed(&m0, "ok", 2) == 2);
        kw_arch_irq_restore(key);
    }
    UNTIL(RX == 0 || kw_serial_rx_avail(UART0) == 2u);
    CHECK(kw_serial_read(UART0, b, 16, KW_NO_WAIT) == 2 && memcmp(b, "ok", 2) == 0);
    CHECK(kw_serial_get_stats(UART0, &st) == KW_OK && st.rx_errors - s0.rx_errors == 3 && st.rx_overruns == s0.rx_overruns);
}

/* The handler comes too late: 17 bytes for a FIFO of 16, then one more.
 * 핸들러가 너무 늦게 실행된다. 용량이 16인 FIFO에 17바이트가 오고 다시 한 바이트가 온다. */
static void overrun(void *arg)
{
    static const uint8_t b[] = "0123456789ABCDEFG";

    *(uint32_t *)arg = xuart_model_feed(&m0, b, 17);
}

static void test_overrun(void)
{
    struct kw_uart_stats st, s0;
    uint32_t fitted = 0, n = 0;
    uint8_t b[32];
    int r;

    CHECK(kw_serial_get_stats(UART0, &s0) == KW_OK);
    kw_sim_bus_call(overrun, &fitted);
    CHECK(fitted == 16u);
    UNTIL(RX == 0 || room(&m0) == 16u);
#if RX == 0
    while ((r = kw_serial_read(UART0, b + n, sizeof b - n, 5)) > 0)
        n += (uint32_t)r;
#endif
    CHECK(feed(&m0, "H", 1) == 1);
    while ((r = kw_serial_read(UART0, b + n, sizeof b - n, 5)) > 0)
        n += (uint32_t)r;
#if RX == 0 || RX >= 32
    CHECK(n == 17u && memcmp(b, "0123456789ABCDEFH", 17) == 0);     /* a byte behind a loss is a good byte
         * 손실 뒤에 오는 바이트는 정상이다. */
#endif
    CHECK(kw_serial_get_stats(UART0, &st) == KW_OK && st.rx_overruns - s0.rx_overruns == 1 && st.rx_errors == s0.rx_errors);
}

/* ---- the receive callback ------------------------------------------------------------------------------------------
 * 수신 콜백 */
struct cb { uint32_t n, status_or, bad, dead; uint8_t last[64], status[64]; };
static struct cb cb_a, cb_b;

static void cb_common(struct cb *own, struct cb *arg, uint8_t c, uint32_t status)
{
    if (arg != own || value(&own->dead) != 0u || !kw_is_in_isr())
        (void)add(&own->bad, 1);
    if (own->n % 16u == 3u)
        usleep(50);                     /* the next byte of the burst finds that the function has been replaced meanwhile
                                         * 한꺼번에 들어온 다음 바이트를 처리할 때는 이미 함수가 교체되어 있다. */
    own->last[own->n % 64u] = c;
    own->status[own->n % 64u] = (uint8_t)status;
    own->status_or |= status;
    (void)add(&own->n, 1);
}
static void on_a(void *arg, uint8_t c, uint32_t status) { cb_common(&cb_a, arg, c, status); }
static void on_b(void *arg, uint8_t c, uint32_t status) { cb_common(&cb_b, arg, c, status); }

static uint32_t swap_stop;

static void swap_feeder(void *arg)
{
    uint32_t fed = 0;

    while (value(&swap_stop) == 0u) {
        if (room(&m1) >= 4u)
            fed += feed(&m1, "wxyz", 4);
        usleep(20);                     /* else the interrupt core would do nothing but this
                                         * 그렇지 않으면 인터럽트 코어가 이 일만 하게 된다. */
    }
    *(uint32_t *)arg = fed;
    (void)kw_sem_give(&done);
}

static void blocked_reader(void *arg)
{
    uint8_t b[4];

    *(int *)arg = kw_serial_read(UART1, b, sizeof b, KW_FOREVER);
    (void)kw_sem_give(&done);
}

/* A damaged byte between good ones, all there before the handler looks.
 * 정상 바이트 사이에 손상된 바이트가 있다. 핸들러가 확인하기 전에 모두 들어왔다. */
static void mixed_burst(void *arg)
{
    *(uint32_t *)arg = xuart_model_feed(&m1, (const uint8_t *)"123", 3) + xuart_model_feed_err(&m1, 0x55, KW_UART_RX_PARITY) +
                       xuart_model_feed(&m1, (const uint8_t *)"45", 2);
}

static void test_callback(void)
{
    uint32_t i, fed = 0;
    int r1 = 0, r2 = 0;
    uint8_t b;

    while (kw_serial_read(UART1, buf, 64, 3) > 0) { }
    CHECK((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_RXIE) == (RX > 0 ? XUART_CTRL_RXIE : 0u));
    spawn("reader", blocked_reader, &r1, 12, KW_AFFINITY_ANY);
    spawn("reader", blocked_reader, &r2, 12, KW_AFFINITY_ANY);
    (void)kw_thread_sleep(5);
    CHECK(kw_serial_set_rx_callback(UART1, on_a, &cb_a) == KW_OK);
    wait_done(2);
    CHECK(r1 == KW_EINVAL && r2 == KW_EINVAL && kw_serial_read(UART1, &b, 1, KW_NO_WAIT) == KW_EINVAL);
    CHECK((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_RXIE) != 0u);
    CHECK(feed(&m1, "abc", 3) == 3 && feed_err(&m1, 0, KW_UART_RX_BREAK) == 1 && feed_err(&m1, 0x55, KW_UART_RX_FRAME) == 1);
    UNTIL(value(&cb_a.n) == 5u);
    CHECK(memcmp(cb_a.last, "abc\0\x55", 5) == 0 && cb_a.status_or == (KW_UART_RX_BREAK | KW_UART_RX_FRAME));
    cb_a.n = 0;
    kw_sim_bus_call(mixed_burst, &fed);
    CHECK(fed == 6u);
    UNTIL(value(&cb_a.n) == 6u);
    CHECK(memcmp(cb_a.last, "123\x55" "45", 6) == 0);
    CHECK(memcmp(cb_a.status, (const uint8_t[6]){ 0, 0, 0, KW_UART_RX_PARITY, 0, 0 }, 6) == 0);    /* of this byte only
         * 이 바이트에만 해당한다. */
    fed = 0;

    /* Replaced again and again while bytes arrive.
     * 바이트가 도착하는 동안 계속 교체한다. */
    set(&cb_b.dead, 1);
    set(&swap_stop, 0);
    cb_a.n = 0;
    spawn("feeder", swap_feeder, &fed, 10, LAST);
    for (i = 0; i < 10000u; i++) {
        struct cb *now = i % 2u ? &cb_a : &cb_b, *old = i % 2u ? &cb_b : &cb_a;

        set(&now->dead, 0);
        if (kw_serial_set_rx_callback(UART1, i % 2u ? on_a : on_b, now) != KW_OK)
            CHECK(!"set_rx_callback");
        set(&old->dead, 1);             /* from here on the old function must never be entered
                                         * 이제부터 이전 함수에 다시 진입하면 안 된다. */
        /* Exercise both callbacks in each quarter of the run, even if the host
         * pauses the feeder. Keep all 10,000 replacements and the checks below.
         * 송신 스레드가 늦어져도 2,500회마다 양쪽 콜백으로 입력을 받는다.
         * 교체 1만 회와 아래의 검사도 그대로 수행한다. */
        if (i % 2500u == 0u || i % 2500u == 2499u) {
            uint32_t before = value(&now->n);

            UNTIL(value(&now->n) - before >= 16u);
        }
        if (i % 16u == 0u)
            kw_thread_yield();
    }
    set(&swap_stop, 1);
    wait_done(1);
    UNTIL(value(&cb_a.n) + value(&cb_b.n) == fed);
    CHECK(cb_a.bad == 0u && cb_b.bad == 0u && fed > 100u);
    CHECK(kw_serial_set_rx_callback(UART1, NULL, NULL) == KW_OK);
    CHECK((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_RXIE) == (RX > 0 ? XUART_CTRL_RXIE : 0u));
    CHECK(feed(&m1, "x", 1) == 1 && kw_serial_read(UART1, &b, 1, 1000) == 1 && b == 'x');
    CHECK(kw_serial_set_rx_callback(PUART0, on_a, &cb_a) == KW_ENOTSUP);
}

/* The old callback is still running on the interrupt core when it is replaced: the call comes back when it has ended.
 * 이전 콜백이 인터럽트 코어에서 아직 실행 중일 때 교체한다. 이전 콜백이 끝나야 호출이 반환한다. */
static uint32_t slow_inside, slow_swapped;

static void on_slow(void *arg, uint8_t c, uint32_t status)
{
    uint32_t i;

    (void)arg; (void)c; (void)status;
    set(&slow_inside, 1);
    for (i = 0; i < 1000u && value(&slow_swapped) == 0u; i++)
        usleep(200);
    set(&slow_inside, 2);
}

static void test_callback_is_waited_for(void)
{
    uint32_t i, was;
    int r;

    if (cores < 2u)
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(1)) == KW_OK);
    CHECK(kw_serial_set_rx_callback(UART1, on_slow, NULL) == KW_OK && feed(&m1, "s", 1) == 1);
    for (i = 0; i < 100000u && value(&slow_inside) == 0u; i++)
        usleep(50);                     /* no tick comes while the handler stands: this core has to look by itself
                                         * 핸들러가 멈춰 있는 동안에는 틱이 오지 않아 이 코어가 직접 확인해야 한다. */
    CHECK(value(&slow_inside) == 1u);
    r = kw_serial_set_rx_callback(UART1, NULL, NULL);
    was = value(&slow_inside);
    set(&slow_swapped, 1);
    CHECK(r == KW_OK && was == 2u);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

#if RX == 0
/* The callback goes while the handler stands in front of the port lock: the bytes wait in the FIFO for a reader.
 * 핸들러가 포트 잠금 앞에서 멈춘 동안 콜백을 제거한다. 바이트는 FIFO에서 읽어 갈 때까지 기다린다. */
static void test_callback_removed_late(void)
{
    uint32_t i;

    if (cores < 2u)
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(1)) == KW_OK);
    CHECK(kw_serial_set_rx_callback(UART1, nothing, NULL) == KW_OK);
    set(&standing, 0);
    set(&stand_end, 0);
    set(&stand_armed, 1);
    CHECK(feed(&m1, "hello", 5) == 5);
    for (i = 0; i < 100000u && value(&standing) == 0u; i++)
        usleep(50);
    CHECK(value(&standing) == 1u && kw_serial_set_rx_callback(UART1, NULL, NULL) == KW_OK);
    set(&stand_end, 1);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
    (void)kw_thread_sleep(5);
    CHECK(kw_serial_read(UART1, buf, 16, 20) == 5 && memcmp(buf, "hello", 5) == 0);
}
#endif

/* The module of a callback goes while the callback runs and the system is being suspended: the port is not ready any more, and
 * the purge waits all the same.
 * 콜백이 실행 중이고 시스템도 일시 중단되는 도중에 콜백 모듈이 제거된다. 포트가 더 이상 준비 상태가 아니어도 정리 작업은
 * 기다린다. */
static int suspend_result;
static void suspender(void *arg) { (void)arg; suspend_result = kw_pm_suspend(); (void)kw_sem_give(&done); }

static void test_purge_while_stopping(void)
{
    uintptr_t lo = (uintptr_t)on_slow, hi = (uintptr_t)on_slow + 1u;
    uint32_t i, n, was;

    if (cores < 3u)
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(2)) == KW_OK);
    set(&slow_inside, 0);
    set(&slow_swapped, 0);
    CHECK(kw_serial_set_rx_callback(UART1, on_slow, NULL) == KW_OK && feed(&m1, "s", 1) == 1);
    for (i = 0; i < 100000u && value(&slow_inside) == 0u; i++)
        usleep(50);
    spawn("suspender", suspender, NULL, 5, KW_CORE(1));
    for (i = 0; i < 100000u && kw_dev_state(UART1) != KW_DEV_STOPPING; i++)
        usleep(50);
    CHECK(value(&slow_inside) == 1u && kw_dev_state(UART1) == KW_DEV_STOPPING);
    n = kw_dev_cb_purge(lo, hi);
    was = value(&slow_inside);
    set(&slow_swapped, 1);
    CHECK(n == 1u && was == 2u && kw_dev_cb_purge(lo, hi) == 0u);
    wait_done(1);
    CHECK(suspend_result == KW_OK && kw_pm_resume() == 0);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
    CHECK(feed(&m1, "t", 1) == 1 && kw_serial_read(UART1, buf, 1, 1000) == 1 && buf[0] == 't');
}

static void test_purge(void)
{
    uintptr_t lo = (uintptr_t)&cb_a, hi = (uintptr_t)(&cb_a + 1);
    uint8_t b;

    set(&cb_a.dead, 0);
    set(&cb_b.dead, 0);
    cb_a.n = cb_b.n = 0;
    CHECK(kw_serial_purge(lo, hi) == 0u);
    CHECK(kw_serial_set_rx_callback(UART0, on_a, &cb_a) == KW_OK && kw_serial_set_rx_callback(UART1, on_b, &cb_b) == KW_OK);
    CHECK(kw_serial_purge(lo, hi) == 1u && kw_serial_purge(lo, hi) == 0u);
    CHECK(feed(&m0, "q", 1) == 1 && kw_serial_read(UART0, &b, 1, 1000) == 1 && b == 'q');
    CHECK(feed(&m1, "q", 1) == 1);
    UNTIL(value(&cb_b.n) == 1u);
    CHECK(cb_a.n == 0u);
    CHECK(kw_serial_purge((uintptr_t)on_b, (uintptr_t)on_b + 1u) == 1u);    /* by the address of the function
         * 함수 주소로 찾는다. */

    /* On a suspended port: no call after the resume.
     * 일시 중단된 포트에서는 재개 후에도 호출하지 않는다. */
    CHECK(kw_serial_set_rx_callback(UART1, on_a, &cb_a) == KW_OK && kw_pm_suspend() == KW_OK);
    CHECK(kw_serial_set_rx_callback(UART1, on_b, &cb_b) == KW_ENODEV);
    CHECK(kw_dev_cb_purge(lo, hi) == 1u && kw_pm_resume() == 0);
    CHECK((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_RXIE) == (RX > 0 ? XUART_CTRL_RXIE : 0u));
    CHECK(feed(&m1, "r", 1) == 1 && kw_serial_read(UART1, &b, 1, 1000) == 1 && b == 'r' && cb_a.n == 0u);
}

/* ---- transmit -----------------------------------------------------------------------------------------------------
 * 송신 */
static void test_write(void)
{
    uint32_t i;

    CHECK(kw_serial_write(UART1, "x", 0) == 0 && kw_serial_write(UART1, "x", 0x80000000u) == KW_EINVAL);
    for (i = 0; i < 1000u; i++)
        buf[i] = (uint8_t)(i * 13u);
    CHECK(kw_serial_write(UART1, buf, 1000) == 1000);
    CHECK(take_all(&m1, buf + 2000, 1000) == 1000u && memcmp(buf, buf + 2000, 1000) == 0);
    CHECK(kw_serial_flush(UART1, 100) == KW_OK && wire_idle(&m1));
    UNTIL((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_TXIE) == 0u);
    CHECK(kw_serial_write(UART0, buf + 1, 33) == 33);           /* an odd address, the slow port / 홀수 주소와 느린 포트 */
    CHECK(take_all(&m0, buf + 2000, 33) == 33u && memcmp(buf + 1, buf + 2000, 33) == 0);
    CHECK(kw_serial_write(PUART0, buf, 500) == 500);
    CHECK(take_all(&mp, buf + 2000, 500) == 500u && memcmp(buf, buf + 2000, 500) == 0);
}

/* The transmit interrupt 0 to 40 accesses or, while everybody waits, ticks late: no wake-up of a writer is lost. The safety
 * time-out would take a second.
 * 송신 인터럽트를 접근 0~40회만큼, 모두 대기 중일 때는 그만큼의 틱 동안 늦춘다. 쓰기 스레드가 깨우기 신호를 놓치면 안 된다.
 * 안전용 타임아웃은 1초다. */
static void test_write_late_irq(void)
{
    uint32_t n, len = 3u * TX + 16u;

    for (n = 0; n <= 40u; n++) {
        kw_tick_t t0 = kw_tick_get();

        irq_late(n);
        CHECK(kw_serial_write(UART1, buf, len) == (int)len);
        CHECK(kw_tick_get() - t0 < 900u);
        CHECK(take_all(&m1, buf + 2000, len) == len && memcmp(buf, buf + 2000, len) == 0);
    }
    irq_late(0);
}

/* Lines of several writers: letter of the writer, then the same letter to the end.
 * 여러 쓰기 스레드가 줄을 출력한다. 각 줄은 해당 스레드의 문자로 시작하고 끝까지 같은 문자를 쓴다. */
struct writer { char letter; uint8_t atomic; uint16_t len; uint32_t lines; };

static void line_writer(void *arg)
{
    const struct writer *w = arg;
    uint8_t line[128];
    uint32_t i;

    memset(line, w->letter, sizeof line);
    for (i = 0; i < w->lines; i++) {
        int r = w->atomic ? kw_serial_write_atomic(UART1, line, w->len) : kw_serial_write(UART1, line, w->len);

        if (r != w->len)
            CHECK(!"a line was cut");
        if (i % 8u == 0u)
            kw_thread_yield();
    }
    (void)kw_sem_give(&done);
}

static uint8_t collected[70000];
static uint32_t ncollected;

static void writers(const struct writer *w, int n)
{
    uint32_t total = 0;
    int i;

    for (i = 0; i < n; i++) {
        total += w[i].lines * w[i].len;
        spawn("writer", line_writer, (void *)(uintptr_t)&w[i], 12, i == 0 ? KW_CORE(0) : i == 1 ? LAST : KW_AFFINITY_ANY);
    }
    ncollected = take_all(&m1, collected, total);
    wait_done(n);
    CHECK(ncollected == total && take(&m1, buf, 1) == 0u);
}

/* How many bytes of `letter` have arrived.
 * 도착한 letter 문자의 바이트 수 */
static uint32_t bytes_of(char letter)
{
    uint32_t i, n = 0;

    for (i = 0; i < ncollected; i++)
        n += collected[i] == (uint8_t)letter;
    return n;
}

static void test_two_writers(void)
{
    static const struct writer small[2] = { { 'a', 0, 16, 200 }, { 'b', 0, 16, 200 } };
    static const struct writer large[2] = { { 'a', 0, 40, 200 }, { 'b', 0, 40, 200 } };
    static const struct writer atomic[3] = { { 'a', 1, 120, 60 }, { 'b', 1, 120, 60 }, { 'c', 0, 5, 200 } };
    uint32_t n, i, run;

    writers(small, 2);
    CHECK(bytes_of('a') == 3200u);
    CHECK(bytes_of('b') == 3200u);
    writers(large, 2);
    CHECK(bytes_of('a') == 8000u);
    CHECK(bytes_of('b') == 8000u);

    /* Whole lines: seen without the letters of the plain writer, every run is a multiple of a line.
     * 온전한 줄인지 검사한다. 일반 쓰기 스레드의 문자를 빼고 보면 같은 문자가 연속되는 길이는 항상 한 줄 길이의 정수배다. */
    writers(atomic, 3);
    CHECK(bytes_of('c') == 1000u);
    run = 0;
    for (i = n = 0; i < ncollected; i++) {
        if (collected[i] == 'c')
            continue;
        if (n != 0u && collected[i] != buf[0]) {
            run += n % 120u;
            n = 0;
        }
        buf[0] = collected[i];
        n++;
    }
    CHECK(run + n % 120u == 0u);
}

/* Both wait for the ring all the time, and each gets its tokens: the safety time-out would take a second.
 * 둘 다 계속 링 버퍼를 기다리며 각자 토큰을 받는다. 안전용 타임아웃은 1초다. */
static void test_two_waiting_writers(void)
{
    static const struct writer w[2] = { { 'a', 0, 120, 5 }, { 'b', 0, 120, 5 } };
    uint32_t round;

    for (round = 0; round < 8u; round++) {
        kw_tick_t t0 = kw_tick_get();

        writers(w, 2);
        CHECK(kw_tick_get() - t0 < 900u);
        CHECK(bytes_of('a') == 600u && bytes_of('b') == 600u);
    }
}

/* ---- settings that change under load ------------------------------------------------------------------------
 * 부하가 걸린 상태에서 설정 변경 */
static uint32_t steady_stop, steady_sent;

/* The transmitter never runs empty by itself, and with a ring the writer never finds it full: nothing makes it wait.
 * 송신기는 저절로 비지 않고 링 버퍼를 쓰면 쓰기 스레드가 가득 찬 링 버퍼를 만날 일도 없다. 따라서 기다릴 이유가 없다. */
static void steady_writer(void *arg)
{
    const uint32_t len = TX == 0 || TX >= 16 ? 7u : 1u;

    (void)arg;
    while (value(&steady_stop) == 0u) {
        int r = 0;

#if TX > 0
        if (kw_ring_used(&PORT(UART1)->tx_ring) > TX / 2u) {
            usleep(20);
            kw_thread_yield();
            continue;
        }
#endif
        r = kw_serial_write(UART1, "0123456", len);
        if (r > 0)
            steady_sent += (uint32_t)r;
        if (TX == 0)
            (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

#if TX == 0
static void configurer(void *arg) { (void)kw_serial_configure(UART1, arg); }
static void forty_writer(void *arg)
{
    static const char text[] = "0123456789012345678901234567890123456789";
    uint32_t n = 0;
    int r;

    (void)arg;
    while (n < 40u) {                       /* it stops early while the line stands still
                                             * 라인이 멈춰 있는 동안 일찍 정지한다. */
        r = kw_serial_write(UART1, &text[n], 40u - n);
        n += r > 0 ? (uint32_t)r : 0u;
    }
}
#endif

static void test_configure_under_load(void)
{
    struct kw_uart_config c = { .baud = 50000, .data_bits = 8, .stop_bits = 1 }, before;
    uint32_t i, r, got = 0, aborted = m1.aborted;

    CHECK(kw_serial_flush(UART1, 1000) == KW_OK && kw_serial_get_config(UART1, &before) == KW_OK);
    set(&steady_stop, 0);
    steady_sent = 0;
    spawn("steady", steady_writer, NULL, 12, LAST);        /* less urgent than this thread, which may share its core
                                                            * 이 스레드보다 우선순위가 낮고 같은 코어를 쓸 수도 있다. */
    for (i = 0; i < 60u; i++) {
        kw_tick_t t0 = kw_tick_get();

        c.baud = i % 2u ? 50000 : 40000;
        CHECK(kw_serial_configure(UART1, &c) == KW_OK);
        CHECK(kw_tick_get() - t0 < 90u);        /* the transmitter ran empty, not the time out / 타임아웃 전에 송신기가 비었다. */
        got += take(&m1, buf, sizeof buf);
        (void)kw_thread_sleep(2);
    }
    set(&steady_stop, 1);
    wait_done(1);
    CHECK(kw_serial_flush(UART1, 1000) == KW_OK);
    while ((r = take(&m1, buf, sizeof buf)) != 0u)
        got += r;
    CHECK(got == steady_sent && got > 500u && m1.aborted == aborted);
#if TX == 0
    /* The thread that changes the settings is killed while it waits: writers go on after a moment.
     * 설정을 변경하는 스레드가 대기 중에 강제로 종료된다. 잠시 뒤 쓰기 스레드들이 계속 진행한다. */
    {
        kw_thread_t *t;

        freeze(&m1, 1);
        CHECK(kw_serial_write(UART1, "0123456", 7) == 7);
        t = spawn("config", configurer, &c, 9, KW_AFFINITY_ANY);
        UNTIL((PORT(UART1)->flags & KW_SERIAL_PF_CONFIG) != 0u);
        CHECK(kw_thread_abort(t) == KW_OK && kw_thread_join(t, 1000) == KW_OK);
        freeze(&m1, 0);
        CHECK(kw_serial_write(UART1, "789", 3) == 3 && take_all(&m1, buf, 10) == 10u && memcmp(buf, "0123456789", 10) == 0);
        /* A full FIFO is where a writer waits: once, and then the mark that nobody owns is gone.
         * FIFO가 가득 차서 쓰기 스레드가 한 번 대기한다. 그 뒤에는 소유자 없는 표시가 사라진다. */
        freeze(&m1, 1);
        t = spawn("forty", forty_writer, NULL, 12, LAST);
        UNTIL((PORT(UART1)->flags & KW_SERIAL_PF_CONFIG) == 0u);
        freeze(&m1, 0);
        CHECK(kw_thread_join(t, 1000) == KW_OK && take_all(&m1, buf, 40) == 40u);
    }
#endif
    CHECK(kw_serial_configure(UART1, &before) == KW_OK && (PORT(UART1)->flags & KW_SERIAL_PF_CONFIG) == 0u);
}

#if TX >= 16
/* A write that fits is one piece: while the transmitter stands, two threads put 8 bytes each into the ring.
 * 공간에 들어가는 쓰기는 한 번에 처리한다. 송신기가 멈춘 동안 두 스레드가 각각 8바이트씩 링 버퍼에 넣는다. */
static void test_small_write_is_whole(void)
{
    static const struct writer w[2] = { { 'a', 0, 8, 1 }, { 'b', 0, 8, 1 } };
    uint32_t round, i;

    for (round = 0; round < 200u; round++) {
        spawn("writer", line_writer, (void *)(uintptr_t)&w[0], 12, KW_CORE(0));
        spawn("writer", line_writer, (void *)(uintptr_t)&w[1], 12, LAST);
        ncollected = take_all(&m1, collected, 16);
        wait_done(2);
        CHECK(ncollected == 16u && bytes_of('a') == 8u && bytes_of('b') == 8u);
        for (i = 0; i < 8u; i++)
            CHECK(collected[i] == collected[0]);
        if (nthreads > MAX_THREADS - 60u)
            break;
    }
}
#endif

static uint32_t isr_wrote, isr_bad;

static void hook_writes(void)
{
    if (value(&isr_wrote) < 3000u) {
        if (kw_serial_write(UART1, "iii", 3) != 3 || kw_serial_write_atomic(UART1, "j", 1) != 1)
            (void)add(&isr_bad, 1);
        (void)add(&isr_wrote, 4);
    }
}

/* A thread writes, a second one writes polled, and a handler writes after every register access of the two.
 * 한 스레드는 일반 쓰기를 하고 다른 스레드는 폴링으로 쓴다. 두 스레드가 레지스터에 접근할 때마다 핸들러가 쓴다. */
static void polled_writer(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 200u; i++)
        CHECK(kw_serial_write_polled(UART1, "ppppp", 5) == 5u);
    (void)kw_sem_give(&done);
}

static void test_handler_writes(void)
{
    static const struct writer w = { 'a', 0, 40, 50 };
    uint32_t all;

    isr_wrote = isr_bad = 0;
    uhook_fn = hook_writes;
    set(&noisy, 1);
    spawn("writer", line_writer, (void *)(uintptr_t)&w, 12, KW_CORE(0));
    spawn("polled", polled_writer, NULL, 12, LAST);
    ncollected = 0;
    while (kw_sem_take(&done, KW_NO_WAIT) != KW_OK) {
        ncollected += take(&m1, collected + ncollected, (uint32_t)sizeof collected - ncollected);
        (void)kw_thread_sleep(1);
    }
    wait_done(1);
    set(&noisy, 0);
    (void)kw_thread_sleep(2);
    uhook_fn = NULL;
    all = 2000u + 1000u + value(&isr_wrote);
    ncollected += take_all(&m1, collected + ncollected, all - ncollected);
    CHECK(ncollected == all && isr_bad == 0u && isr_wrote >= 100u);
    CHECK(bytes_of('a') == 2000u);
    CHECK(bytes_of('p') == 1000u);
}

/* One handler call against a full ring: nothing is lost and the order holds.
 * 링 버퍼가 가득 찼을 때 핸들러를 한 번 호출한다. 손실이 없고 순서가 유지된다. */
static void isr_write_20(void *arg) { *(int *)arg = kw_serial_write(UART1, "abcdefghijklmnopqrst", 20); }

static void test_handler_full_ring(void)
{
    uint32_t want = 17u + TX;           /* FIFO, shift register, ring / FIFO, 시프트 레지스터, 링 버퍼 */
    int r = 0;

    freeze(&m1, 1);
    memset(buf, '-', want);
    CHECK(kw_serial_write(UART1, buf, want) == (int)want);
#if TX > 0
    UNTIL(kw_ring_used(&PORT(UART1)->tx_ring) == TX);
#endif
    freeze(&m1, 0);
    kw_sim_isr(cores - 1u, isr_write_20, &r);
    CHECK(r == 20);
    CHECK(take_all(&m1, buf + 100, want + 20u) == want + 20u);
    CHECK(memcmp(buf + 100, buf, want) == 0 && memcmp(buf + 100 + want, "abcdefghijklmnopqrst", 20) == 0);
}

/* The class asks the driver once for a write that fits.
 * 공간에 들어가는 쓰기는 클래스가 드라이버에 한 번만 요청한다. */
static void test_one_jump(void)
{
    uint32_t fills = puart_fills;
    uint64_t a0 = kw_sim_access_count();

    CHECK(kw_serial_write(PUART0, "0123456789abcdef", 16) == 16);
    CHECK(puart_fills - fills == 1u && kw_sim_access_count() - a0 == 32u);
    CHECK(take_all(&mp, buf, 16) == 16u);
    fills = puart_reads;
    CHECK(feed(&mp, "0123456789abcde", 15) == 15);
    CHECK(kw_serial_read(PUART0, buf, 64, KW_NO_WAIT) == 15 && puart_reads - fills == 1u);
    CHECK(kw_serial_flush(PUART0, 10) == KW_ENOTSUP);
}

static void test_flow_control(void)
{
    struct kw_uart_config c, slow;
    uint64_t t0;
    uint32_t n;

    CHECK(kw_serial_flush(UART1, 1000) == KW_OK);
    hold(&m1, 1);
    t0 = kw_sim_time_us();
    CHECK(kw_serial_write_polled(UART1, buf, 40) == 16u);       /* the FIFO; then 20 ms without room
                                                                 * FIFO를 채운 뒤 20 ms 동안 공간이 나지 않는다. */
    CHECK(kw_sim_time_us() - t0 >= 20000u);
#if TX == 0
    CHECK(kw_serial_write(UART1, buf, 40) == KW_ETIMEOUT);
#endif
    CHECK(kw_serial_flush(UART1, 30) == KW_ETIMEOUT);
    CHECK(kw_serial_flush(UART1, 60001) == KW_EINVAL);
    hold(&m1, 0);
    n = take_all(&m1, buf + 100, 16);
    CHECK(n == 16u && kw_serial_flush(UART1, 100) == KW_OK && take(&m1, buf, 1) == 0u);

    freeze(&m0, 1);                                             /* the same for the console: it drops the byte
                                                                 * 콘솔에서도 같은 경우를 검사한다. 콘솔은 바이트를 버린다. */
    memset(buf, 'f', 17);
    CHECK(kw_serial_write_polled(UART0, buf, 17) == 17u);
    kw_console_putc('X');
    freeze(&m0, 0);
    CHECK(take_all(&m0, buf + 100, 18) == 17u);

    /* The limit is the time without progress, not that of the call: 200 bytes at 9600 baud take 0.2 s.
     * 제한 시간은 진행이 없는 구간에 적용한다. 호출 전체가 아니라서 9600 baud로 200바이트를 보내는 데 0.2 s가 걸려도 된다. */
    CHECK(kw_serial_get_config(UART0, &c) == KW_OK);
    slow = c;
    slow.baud = 9600;
    CHECK(kw_serial_configure(UART0, &slow) == KW_OK);
    memset(buf, 'p', 200);
    CHECK(kw_serial_write_polled(UART0, buf, 200) == 200u && take_all(&m0, buf + 1000, 200) == 200u);
    CHECK(kw_serial_configure(UART0, &c) == KW_OK);
}

/* ---- the output of a fault -----------------------------------------------------------------------------------------
 * 결함 정보 출력 */
static void fault_text(void *arg)
{
    const char *s = arg;

    while (*s != '\0')
        kw_console_fault_putc(NULL, *s++);
}

static void fault_dump(void *arg)
{
    kw_fault_print(arg, kw_console_fault_putc, NULL);
}

static void fault_end(void *arg) { (void)arg; kw_console_fault_end(); }

static void test_fault(void)
{
    static char text[] = "FAULT!\r\n", two[] = "!!";
    kw_fault_info_t info;
    uint64_t t0;
    uint32_t n;

    CHECK(kw_serial_flush(UART0, 1000) == KW_OK && take(&m0, buf, 1000) == 0u);
#if TX == 16
    freeze(&m0, 1);
    memset(buf, 'r', 27);
    CHECK(kw_serial_write(UART0, buf, 27) == 27);
    UNTIL(kw_ring_used(&PORT(UART0)->tx_ring) == 10u);          /* 16 in the FIFO, 1 on the line, 10 in the ring
                                                                 * FIFO에 16개, 라인에 1개, 링 버퍼에 10개 */
    freeze(&m0, 0);
    kw_sim_isr(cores - 1u, fault_text, text);
    CHECK((xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_TXIE) == 0u && PORT(UART0)->panic == 1);
    n = take_all(&m0, buf, 27u + 8u);
    CHECK(n == 17u + 8u + (10u - kw_ring_used(&PORT(UART0)->tx_ring)));
    CHECK(strstr((const char *)memcpy(buf + 1000, buf, n), text) != NULL);
    n = kw_ring_used(&PORT(UART0)->tx_ring);
    CHECK(n == 10u);                                            /* the handler leaves the ring alone
                                                                 * 핸들러는 링 버퍼를 건드리지 않는다. */
    kw_uart_tx_irq(UART0, 1);                                   /* as a writer that has not seen the fault yet
                                                                 * 아직 결함을 감지하지 못한 쓰기 스레드처럼 동작한다. */
    UNTIL((xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_TXIE) == 0u);
    CHECK(kw_ring_used(&PORT(UART0)->tx_ring) == 10u);
    kw_sim_isr(cores - 1u, fault_end, NULL);
    CHECK(PORT(UART0)->panic == 0 && kw_serial_flush(UART0, 1000) == KW_OK);
    CHECK(take_all(&m0, buf, 11) == 10u && buf[0] == 'r' && buf[9] == 'r');

    /* The same with a thread that writes during the dump: polled, behind what the ring holds.
     * 덤프 중에 쓰는 스레드를 추가해 같은 테스트를 한다. 링 버퍼에 든 데이터 뒤에서 폴링으로 쓴다. */
    freeze(&m0, 1);
    memset(buf, 'r', 27);
    CHECK(kw_serial_write(UART0, buf, 27) == 27);
    UNTIL(kw_ring_used(&PORT(UART0)->tx_ring) == 10u);
    freeze(&m0, 0);
    kw_sim_isr(cores - 1u, fault_text, text);
    CHECK(kw_serial_write(UART0, "thread", 6) == 6 && kw_ring_used(&PORT(UART0)->tx_ring) == 0u);
    CHECK((xuart_model_reg(&m0, XUART_CTRL) & XUART_CTRL_TXIE) == 0u);
    CHECK(take_all(&m0, buf, 41) == 41u && memcmp(buf + 25, "rrrrrrrrrrthread", 16) == 0);
    kw_sim_isr(cores - 1u, fault_end, NULL);
    CHECK(kw_serial_write(UART0, "after", 5) == 5 && take_all(&m0, buf, 5) == 5u && memcmp(buf, "after", 5) == 0);
#else
    kw_sim_isr(cores - 1u, fault_text, text);
    CHECK(take_all(&m0, buf, 8) == 8u && memcmp(buf, text, 8) == 0);
    kw_sim_isr(cores - 1u, fault_end, NULL);
#endif

    /* A line that stands still does not hold a fault handler: 20 ms for each character, which is then dropped.
     * 멈춘 라인이 결함 핸들러를 계속 붙잡지는 않는다. 문자마다 20 ms 기다린 뒤 버린다. */
    freeze(&m0, 1);
    memset(buf, 'f', 17);
    CHECK(kw_serial_write_polled(UART0, buf, 17) == 17u);
    t0 = kw_sim_time_us();
    kw_sim_isr(cores - 1u, fault_text, two);
    t0 = kw_sim_time_us() - t0;
    CHECK(t0 >= 40000u && t0 < 500000u);
    kw_sim_isr(cores - 1u, fault_end, NULL);
    freeze(&m0, 0);
    CHECK(take_all(&m0, buf, 18) == 17u);

    /* The record of a fault through the real formatter.
     * 실제 포매터를 통한 결함 기록 */
    memset(&info, 0, sizeof info);
    info.vector = KW_FAULT_HARD;
    info.pc = 0x1234ABCDu;
    info.frame_valid = 1;
    memcpy(info.name, "culprit", 8);
    kw_sim_isr(cores - 1u, fault_dump, &info);
    kw_sim_isr(cores - 1u, fault_end, NULL);
    n = take_all(&m0, buf, 3000);
    buf[n] = 0;
    CHECK(n > 40u && strstr((char *)buf, "1234abcd") != NULL && strstr((char *)buf, "culprit") != NULL);
}

/* ---- suspend and resume ----------------------------------------------------------------------------------------------
 * 일시 중단과 재개 */
struct user { int r; };
static struct user users[4];

static void forever_reader(void *arg)
{
    uint8_t b[4];

    ((struct user *)arg)->r = kw_serial_read(UART1, b, sizeof b, KW_FOREVER);
    (void)kw_sem_give(&done);
}

static void long_writer(void *arg)
{
    ((struct user *)arg)->r = kw_serial_write(UART1, buf, 100);
    (void)kw_sem_give(&done);
}

/* A count, or no byte at all: stopped before the first one, or 20 ms in front of a frozen transmitter without a ring.
 * 바이트 수를 반환하거나 한 바이트도 보내지 않는다. 첫 바이트 전에 멈췄거나 링 버퍼 없이 멈춘 송신기를 20 ms 기다린 경우다. */
static int writer_result(int r) { return r > 0 || r == KW_ENODEV || (TX == 0 && r == KW_ETIMEOUT); }
static uint32_t count_of(int r) { return r > 0 ? (uint32_t)r : 0u; }

static void test_suspend(void)
{
    static const struct kw_uart_config c = { .baud = 500000, .data_bits = 8, .stop_bits = 1, .flow = KW_UART_FLOW_RTSCTS };
    struct kw_uart_config d;
    struct kw_uart_stats st;
    uint32_t round, sent, n;
    uint64_t before;
    kw_tick_t t0;

    CHECK(kw_serial_configure(UART1, &c) == KW_OK);
    /* The FIFO is full and nobody waits: suspend gives the bytes the time to leave.
     * FIFO가 가득 차고 아무도 기다리지 않는다. 일시 중단할 때 바이트를 내보낼 시간을 준다. */
    memset(buf, 'l', 16);
    n = m1.aborted;
    CHECK(kw_serial_write_polled(UART1, buf, 16) == 16u && kw_pm_suspend() == KW_OK);
    CHECK(m1.aborted == n && kw_pm_resume() == 0 && take_all(&m1, collected, 16) == 16u);
    for (round = 0; round < 6u; round++) {
        uint32_t stopped = m1.aborted;

        memset(buf, 's', 100);
        if (round % 2u)
            freeze(&m1, 1);                                     /* the writers are certainly inside
                                                                 * 쓰기 스레드들은 확실히 진입했다. */
        spawn("reader", forever_reader, &users[0], 11, KW_AFFINITY_ANY);
        spawn("reader", forever_reader, &users[1], 12, KW_AFFINITY_ANY);
        spawn("writer", long_writer, &users[2], 12, LAST);
        spawn("writer", long_writer, &users[3], 12, KW_AFFINITY_ANY);
        if (round % 2u)
            (void)kw_thread_sleep(round);
        t0 = kw_tick_get();
        CHECK(kw_pm_suspend() == KW_OK);
        CHECK(kw_tick_get() - t0 < 900u);                       /* the waiting writer was told, not timed out
                                                                 * 대기하던 쓰기 스레드가 타임아웃 전에 통지를 받았다. */
        CHECK(kw_dev_state(UART1) == KW_DEV_SUSPENDED && uclk_on == 0u && xuart_model_reg(&m1, XUART_CTRL) == 0u);
        wait_done(4);
        CHECK(users[0].r == KW_ENODEV && users[1].r == KW_ENODEV);
        CHECK(writer_result(users[2].r) && writer_result(users[3].r));
        before = kw_sim_access_count();
        CHECK(kw_serial_write(UART1, "x", 1) == KW_ENODEV && kw_serial_write_polled(UART1, "x", 1) == 0u);
        CHECK(kw_serial_read(UART1, buf + 200, 1, KW_NO_WAIT) == KW_ENODEV && kw_serial_configure(UART1, &c) == KW_ENODEV);
        CHECK(kw_serial_get_config(UART1, &d) == KW_ENODEV && kw_serial_get_stats(UART1, &st) == KW_ENODEV);
        console_use();                                          /* the console is suspended, too / 콘솔도 일시 중단된다. */
        CHECK(kw_sim_access_count() == before);
        freeze(&m1, 0);
        CHECK(kw_pm_resume() == 0 && kw_dev_is_ready(UART1));
        CHECK(xuart_model_baud(&m1) == 500000u && (xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_FLOW) != 0u);
        CHECK((xuart_model_reg(&m1, XUART_CTRL) & XUART_CTRL_RXIE) == (RX > 0 ? XUART_CTRL_RXIE : 0u));
        CHECK(kw_serial_get_config(UART1, &d) == KW_OK && memcmp(&c, &d, sizeof c) == 0);
        /* What the calls have reported has left, but for what stood in the FIFO of a frozen transmitter. The ring keeps
         * its bytes over the suspend.
         * 멈춘 송신기의 FIFO에 남은 것 외에는 호출이 보고한 바이트가 모두 나갔다. 일시 중단 중에도 링 버퍼는 바이트를
         * 보관한다. */
        sent = count_of(users[2].r) + count_of(users[3].r);
        n = take_all(&m1, collected, sent);
        CHECK(n + (m1.aborted - stopped) == sent);
        CHECK(round % 2u != 0u || m1.aborted == stopped);
        CHECK(feed(&m1, "up", 2) == 2 && kw_serial_read(UART1, buf + 200, 1, 1000) == 1 && buf[200] == 'u');
        while (kw_serial_read(UART1, buf + 200, 1, 3) > 0) { }
    }
}

/* The handler is in the middle when the device is suspended: suspend waits for it, and it never meets a dead block.
 * 장치가 일시 중단될 때 핸들러가 실행 중이다. 일시 중단은 핸들러를 기다리므로 핸들러가 꺼진 블록에 접근할 일은 없다. */
static void test_suspend_in_handler(void)
{
    uint32_t i, was;
    int r;

    if (cores < 2u)
        return;
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(1)) == KW_OK);
    CHECK(kw_serial_set_rx_callback(UART1, nothing, NULL) == KW_OK);
    set(&standing, 0);
    set(&stand_end, 0);
    set(&stand_armed, 1);
    CHECK(feed(&m1, "h", 1) == 1);
    for (i = 0; i < 100000u && value(&standing) == 0u; i++)
        usleep(50);
    CHECK(value(&standing) == 1u);
    r = kw_pm_suspend();
    was = value(&standing);
    set(&stand_end, 1);
    CHECK(r == KW_OK && was == 2u);
    CHECK(kw_sim_violations == 0u);                             /* the rest of the handler has met a block with a clock
                                                                 * 핸들러의 나머지 처리 동안에도 블록의 클록이 켜져 있었다. */
    CHECK(kw_pm_resume() == 0 && kw_serial_set_rx_callback(UART1, NULL, NULL) == KW_OK);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* ---- the end -----------------------------------------------------------------------------------------------------------
 * 종료 */
static void test_mutex_initial_value(void)
{
#if TX > 0
    CHECK(PORT(UART1)->tx_lock.owner == NULL && PORT(UART1)->tx_lock.nwait == 0u && PORT(UART0)->tx_lock.owner == NULL);
#endif
    CHECK(kw_serial_write_atomic(UART1, "end", 3) == 3 && take_all(&m1, buf, 3) == 3u);
}

static void test_no_violation(void)
{
    if (kw_sim_violations != 0u)
        printf("  last violation: %s\n", kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_sim_dma_live() == 0u);
    CHECK(kw_irq_spurious == 0u && m0.out_lost + m1.out_lost + mp.out_lost == 0u);
    CHECK(m2.nread + m2.nwrite + m3.nread + m3.nwrite == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_devices)
    KW_TEST(test_settings)
    KW_TEST(test_not_ready)
    KW_TEST(test_read)
#if RX >= 64
    KW_TEST(test_read_blocks)
    KW_TEST(test_ring_fills)
#endif
#if RX >= 16
    KW_TEST(test_burst_for_two)
#endif
    KW_TEST(test_rx_errors)
    KW_TEST(test_overrun)
    KW_TEST(test_callback)
    KW_TEST(test_callback_is_waited_for)
#if RX == 0
    KW_TEST(test_callback_removed_late)
#endif
    KW_TEST(test_purge_while_stopping)
    KW_TEST(test_purge)
    KW_TEST(test_write)
    KW_TEST(test_write_late_irq)
    KW_TEST(test_two_writers)
    KW_TEST(test_two_waiting_writers)
    KW_TEST(test_configure_under_load)
#if TX >= 16
    KW_TEST(test_small_write_is_whole)
#endif
    KW_TEST(test_handler_writes)
    KW_TEST(test_handler_full_ring)
    KW_TEST(test_one_jump)
    KW_TEST(test_flow_control)
    KW_TEST(test_fault)
    KW_TEST(test_suspend)
    KW_TEST(test_suspend_in_handler)
    KW_TEST(test_rx_stress)
    KW_TEST(test_mutex_initial_value)
    KW_TEST(test_no_violation)
KW_TESTS_END
