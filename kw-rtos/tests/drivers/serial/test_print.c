/* Host test: kw_serial_write_text(), kw_serial_printf(), kw_printf() and kw_console_dev() on the real kernel and the model
 * UART: line ends, results, whole lines from several threads, threads that are ended while they print, by an unload and by
 * a fault, and callers that cannot wait.
 * 실제 커널과 모델 UART에서 kw_serial_write_text(), kw_serial_printf(), kw_printf(), kw_console_dev()를 호스트로 테스트한다.
 * 줄 끝 처리와 반환값, 여러 스레드가 출력한 온전한 줄, 출력 중 언로드나 결함으로 종료되는 스레드, 기다릴 수 없는 호출자를
 * 검사한다. */
#include <limits.h>
#include "serial_bench.h"
#include "kw_internal.h"                /* kw_thread_scan_range(), as the loader calls it
                                         * 로더가 호출하는 방식의 kw_thread_scan_range() */
#include <kw/fmt.h>
#include <kw/kw_fault.h>

const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }      /* every caller is firmware
     * 모든 호출자가 펌웨어다. */

#define UART0 (&kw_dev_uart0)
#define UART1 (&kw_dev_uart1)

static struct xuart_model m0, m1, m2, m3, mp;
static char got[60000];

/* Without the attribute of the prototypes: the texts of the formatter hold formats that the compiler warns of.
 * 포매터의 테스트 문자열에 컴파일러가 경고하는 형식이 들어 있으므로 함수 원형에서 속성을 뺀다. */
static int (*print)(const char *fmt, ...) = kw_printf;

/* What the far end has got since the last call, as a string.
 * 지난 호출 이후 반대편에서 받은 내용을 문자열로 반환한다. */
static const char *text_at(struct xuart_model *m)
{
    CHECK(kw_serial_flush(m == &m0 ? UART0 : UART1, 5000) == KW_OK);
    UNTIL(wire_idle(m));
    got[take(m, got, 1000)] = '\0';
    return got;
}

void kw_test_boot(void)
{
    static struct kw_sim_region r[5];
    struct { struct xuart_model *m; uintptr_t base; uint32_t irq; const char *name; } u[] = {
        { &m0, KW_DT_UART0_REG_BASE, KW_DT_UART0_IRQ, "uart0" }, { &m1, KW_DT_UART1_REG_BASE, KW_DT_UART1_IRQ, "uart1" },
        { &m2, KW_DT_UART2_REG_BASE, KW_DT_UART2_IRQ, "uart2" }, { &m3, KW_DT_UART3_REG_BASE, KW_DT_UART3_IRQ, "uart3" } };
    uint32_t i, n;

    kw_sim_bus_reset();
    for (i = 0; i < 4u; i++)
        place(u[i].m, &r[i], &kw_sim_host_env, u[i].base, (struct kw_sim_model_cfg){ .irq = { u[i].irq }, .param = { 16, 0, i },
              .link = { &uclk_on } }, u[i].name);
    place(&mp, &r[4], &kw_sim_host_env, KW_DT_PUART0_REG_BASE, (struct kw_sim_model_cfg){ .irq = { 40 } }, "puart0");

    CHECK(kw_console_dev() == UART0);
    CHECK(kw_serial_printf(NULL, "%s", "") == KW_EINVAL);
    CHECK(kw_serial_printf(NULL, "%d", 1) == KW_EINVAL);
#if defined(KW_DT_HAS_REGISTRY)
    CHECK(kw_serial_printf(&(const struct kw_device){ 0 }, "%s", "") == KW_EINVAL);
#endif
    CHECK(kw_printf("%d\n", 1) == KW_ENODEV && kw_serial_write_text(UART0, "a\n", 2) == KW_ENODEV);
    CHECK(kw_dev_init(0) == 0);
    /* Nothing schedules yet: polled, without the lock, and longer than the FIFO.
     * 아직 스케줄링을 하지 않는다. 잠금 없이 폴링하며 FIFO보다 긴 데이터를 보낸다. */
    CHECK(kw_serial_line_lock() == 0);
    CHECK(kw_printf("boot %d %40s|\n", 5, "") == 49);
    kw_sim_time_advance(20000);
    n = xuart_model_take(&m0, (uint8_t *)got, 100);
    CHECK(n == (TX > 0 ? n : 50u) && memcmp(got, "boot 5 ", 7) == 0);
    if (n < 50u) {                      /* the last bytes wait in the ring for the interrupts
                                         * 마지막 바이트들은 링 버퍼에서 인터럽트를 기다린다. */
        CHECK(n >= 50u - (uint32_t)TX);
    }
}

static void test_devices(void)
{
    CHECK(kw_dev_init(1) == 2);         /* badclk and uart3, as the overlay says / 오버레이에 지정된 badclk와 uart3 */
    (void)text_at(&m0);
}

static void test_write_text(void)
{
    static const struct { const char *in, *out; } t[] = {
        { "", "" }, { "abc", "abc" }, { "\n", "\r\n" }, { "\nab", "\r\nab" }, { "ab\n", "ab\r\n" }, { "a\n\nb", "a\r\n\r\nb" },
        { "\n\n\n", "\r\n\r\n\r\n" }, { "a\r\nb", "a\r\r\nb" }, { "a line that is longer than the FIFO\nand another one\n",
        "a line that is longer than the FIFO\r\nand another one\r\n" } };
    uint32_t i;

    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        CHECK(kw_serial_write_text(UART1, t[i].in, (uint32_t)strlen(t[i].in)) == (int)strlen(t[i].in));
        CHECK(strcmp(text_at(&m1), t[i].out) == 0);
    }
    CHECK(kw_serial_write_text(UART1, "ab\ncd", 3) == 3 && strcmp(text_at(&m1), "ab\r\n") == 0);
    CHECK(kw_serial_write(UART1, "\n", 1) == 1 && strcmp(text_at(&m1), "\n") == 0);     /* the plain call changes nothing
         * 일반 호출은 아무것도 바꾸지 않는다. */
}

static void test_errors(void)
{
    CHECK(kw_serial_write_text(&kw_dev_uart2, "a\nb", 3) == KW_ENODEV && kw_serial_write_text(&kw_dev_uart2, "\n", 1) == KW_ENODEV);
    CHECK(kw_serial_printf(&kw_dev_uart3, "%d", 1) == KW_ENODEV);
    /* An error does not keep the lock: the next one gets it.
     * 오류가 나도 잠금이 남지 않아 다음 호출이 획득한다. */
    CHECK(kw_serial_printf(UART1, "%s", "after") == 5 && strcmp(text_at(&m1), "after") == 0);
#if TX == 0
    /* The transmitter stops in the middle of a text: the call says so, although a part is out.
     * 문자열 전송 도중 송신기가 멈춘다. 일부를 내보냈더라도 호출 결과에 이 사실을 알린다. */
    freeze(&m1, 1);
    CHECK(kw_serial_write_text(UART1, "0123456789012345678901234567890123456789", 40) == KW_ETIMEOUT);     /* 16 were taken
         * 16개를 가져갔다. */
    CHECK(kw_serial_write_text(UART1, "0123456789012345678901234567890123456789\n", 41) == KW_ETIMEOUT);
    CHECK(kw_serial_printf(UART1, "%80s\n", "") == KW_ETIMEOUT);
    freeze(&m1, 0);
    (void)text_at(&m1);
#endif
}

static void test_console(void)
{
    CHECK(kw_printf("%s: %lu\n", "up", 12ul) == 7 && strcmp(text_at(&m0), "up: 12\r\n") == 0);
    CHECK(print("%5d|%-5s|\n%c", -42, "ab", 'z') == 14 && strcmp(text_at(&m0), "  -42|ab   |\r\nz") == 0);
    CHECK(kw_printf("%s", "") == 0 && strcmp(text_at(&m0), "") == 0);
}

/* ---- two threads at once ----------------------------------------------------------------------------
 * 두 스레드가 동시에 실행 */
/* Every line is longer than the pieces of kw_vprint().
 * 모든 줄이 kw_vprint()의 조각보다 길다. */
#define FRONT "0123456789 0123456789 0123456789 0123456789 "

static const char *expected[100];
static uint32_t nexpected;

static void list_texts(void)
{
#define EXPECT_TEXT(want, ...) expected[nexpected++] = (want)
#include "../../lib/fmt/fmt_texts.h"
#undef EXPECT_TEXT
}

#ifdef PRINT_WITHOUT_LOCK
static int put_unlocked(void *ctx, const char *buf, uint32_t len) { return kw_serial_write_text(ctx, buf, len); }
static int print_unlocked(const struct kw_device *dev, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vprint(put_unlocked, (void *)(uintptr_t)dev, fmt, ap);
    va_end(ap);
    return n;
}
#define PRINT print_unlocked
#else
static int (*print_to)(const struct kw_device *dev, const char *fmt, ...) = kw_serial_printf;
#define PRINT print_to
#endif

/* The argument behind the last one is for a format without any: it is never read.
 * 마지막 인자 다음에 둔 인자는 인자를 쓰지 않는 형식용이므로 읽지 않는다. */
#define ONE_LINE(want, format, ...) do { \
        int n_ = who == 0u ? PRINT(UART1, FRONT "A" format "\n", __VA_ARGS__) : PRINT(UART1, FRONT "B" format "\n", __VA_ARGS__); \
        CHECK(n_ == (int)(sizeof FRONT + 1u + strlen(want))); \
        kw_thread_yield();              /* one core, no ring: nothing else would change the thread
                                         * 코어가 하나이고 링 버퍼가 없으면 달리 스레드를 전환할 일이 없다. */ \
    } while (0)

static uint32_t arrived;                /* threads that are ready to print / 출력할 준비가 된 스레드 */

static void print_texts(void *arg)
{
    uint32_t who = (uint32_t)(uintptr_t)arg;

    (void)kw_atomic_add(&arrived, 1);
    while (value(&arrived) < 2u)        /* on a busy computer one of them would else be done before the other has begun
                                         * 바쁜 컴퓨터에서는 이렇게 하지 않으면 하나가 시작하기도 전에 다른 하나가 끝날 수
                                         * 있다. */
        kw_thread_yield();
#define EXPECT_TEXT(want, ...) ONE_LINE(want, __VA_ARGS__, 0)
#include "../../lib/fmt/fmt_texts.h"
#undef EXPECT_TEXT
    (void)kw_sem_give(&done);
}

static uint32_t finished;

static void collect(void *arg)          /* the far end takes everything all the time / 반대편은 모든 데이터를 계속 가져간다. */
{
    uint32_t *n = arg, quiet = 0;

    while (quiet < 50u) {
        uint32_t r = take(&m1, got + *n, (uint32_t)sizeof got - 1u - *n);

        *n += r;
        quiet = r != 0u || value(&finished) == 0u ? 0u : quiet + 1u;
        (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

static void test_two_threads(void)
{
    static uint32_t n;
    uint32_t next[2] = { 0, 0 }, broken = 0, lines = 0, changes = 0, last = 2;
    char *p, *end;

    list_texts();
    CHECK(nexpected > 30u);
    set(&arrived, 0);
    spawn("far end", collect, &n, 5, KW_AFFINITY_ANY);
    spawn("A", print_texts, (void *)0, 12, KW_AFFINITY_ANY);
    spawn("B", print_texts, (void *)1, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(kw_serial_flush(UART1, 10000) == KW_OK);
    set(&finished, 1);
    wait_done(1);
    got[n] = '\0';
    for (p = got; *p != '\0'; p = end + 2) {
        uint32_t who;

        end = strstr(p, "\r\n");
        if (end == NULL) {
            broken++;
            break;
        }
        *end = '\0';
        lines++;
        who = strncmp(p, FRONT, sizeof FRONT - 1u) == 0 ? (uint32_t)(p[sizeof FRONT - 1u] - 'A') : 2u;
        if (who > 1u || next[who] >= nexpected || strcmp(p + sizeof FRONT, expected[next[who]]) != 0) {
            broken++;
            continue;
        }
        next[who]++;
        changes += who != last;
        last = who;
    }
    CHECK(broken == 0u && lines == 2u * nexpected);
    CHECK(next[0] == nexpected && next[1] == nexpected);
    CHECK(changes > 2u);                /* they did run at the same time / 실제로 동시에 실행됐다. */
}

/* ---- a program that is unloaded while it prints --------------------------------------------------------
 * 출력 중 언로드되는 프로그램 */
#define ROUNDS 12u

/* Memory of a program: thread objects and stacks.
 * 프로그램 메모리에 스레드 객체와 스택을 둔다. */
static struct program {
    kw_thread_t t[2];
    uint32_t stack[2][4096];
} program __attribute__((aligned(16)));

static kw_sem_t mid_line, continue_line;
static uint32_t lines_before, split;

static void talk(void *arg)
{
    uint32_t i;
    int held;

    for (i = 0; i < lines_before; i++)
        (void)kw_serial_printf(UART1, FRONT "%s%06lu\n", (const char *)arg, (unsigned long)i);
    /* Exercise an actual owner and an actual waiter at unload, even when
     * a delayed host tick would otherwise overflow the simulated UART.
     * 호스트 틱이 늦어져도 UART가 넘치지 않도록 줄 중간에서 멈춰 소유자와 대기자를 함께 검사한다. */
    held = kw_serial_line_lock();
    CHECK(held == 1);
    CHECK(kw_serial_write_text(UART1, FRONT, split) == (int)split);
    CHECK(kw_sem_give(&mid_line) == KW_OK);
    CHECK(kw_sem_take(&continue_line, KW_FOREVER) == KW_OK);
    (void)kw_serial_printf(UART1, "%s%s%06lu\n", &FRONT[split], (const char *)arg, (unsigned long)i);
    kw_serial_line_unlock(held);
    CHECK(0);                           /* the pending abort must take effect at unlock / 잠금을 풀 때 종료해야 한다. */
}

static void firmware_line(void *arg)
{
    if (kw_serial_printf(UART1, "unloaded %lu\n", (unsigned long)*(uint32_t *)arg) > 0)
        (void)kw_sem_give(&done);
}

/* 1 if `got` holds whole lines of both threads, each counted from 0, and then the line of the firmware.
 * got에 두 스레드가 각각 0부터 번호를 매긴 온전한 줄들이 있고 그 뒤에 펌웨어의 줄이 오면 1이다. */
static int whole_lines(uint32_t round)
{
    uint32_t next[2] = { 0, 0 }, i;
    char want[80], *p = got, *end;

    for (; (end = strstr(p, "\r\n")) != NULL; p = end + 2) {
        *end = '\0';
        i = strlen(p) > sizeof FRONT && p[sizeof FRONT - 1u] == 'B';
        (void)snprintf(want, sizeof want, FRONT "%c%06u", 'A' + (int)i, next[i]);
        if (strcmp(p, want) != 0)
            break;
        next[i]++;
    }
    (void)snprintf(want, sizeof want, "unloaded %u", round);
    return end != NULL && strcmp(p, want) == 0 && end[2] == '\0' && next[0] + next[1] != 0u;
}

/* As the unload does it: the thread that has the line writes it to the end, the one that waits for the line goes at once,
 * and the line is free for the next one.
 * 언로드할 때와 같이 처리한다. 출력 라인을 점유한 스레드는 줄 끝까지 쓰고 대기 중인 스레드는 즉시 종료된다. 다음 호출은 빈
 * 라인을 쓸 수 있다. */
static void test_unload(void)
{
    static uint32_t n, round;
    const uintptr_t lo = (uintptr_t)&program, hi = (uintptr_t)(&program + 1);
    uint32_t i;

    for (round = 0; round < ROUNDS; round++) {
        uint32_t left = 20000;

        n = 0;
        lines_before = 1u + round;
        split = 1u + round * (sizeof FRONT - 2u) / (ROUNDS - 1u);
        kw_sem_init(&mid_line, 0, 1);
        kw_sem_init(&continue_line, 0, 1);
        set(&finished, 0);
        spawn("far end", collect, &n, 5, KW_AFFINITY_ANY);
        for (i = 0; i < 2u; i++)
            CHECK(kw_thread_create(&program.t[i], "talker", talk, (void *)(uintptr_t)(i == 0u ? "A" : "B"), program.stack[i],
                                   sizeof program.stack[i], 12, KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_sem_take(&mid_line, 20000) == KW_OK);
        UNTIL(kw_thread_state(&program.t[0]) == KW_THREAD_BLOCKED && kw_thread_state(&program.t[1]) == KW_THREAD_BLOCKED);
        CHECK(kw_thread_scan_range(lo, hi, 1u) == 2u);
        CHECK(kw_thread_scan_range(lo, hi, 0u) == 1u);
        CHECK(kw_sem_give(&continue_line) == KW_OK);
        while (left != 0u && kw_thread_scan_range(lo, hi, 1u) != 0u) {
            (void)kw_thread_sleep(1);
            left--;
        }
        CHECK(left != 0u);
        memset(&program, 0x5A, sizeof program);             /* the block has gone back to the heap / 블록이 힙으로 반환됐다. */
        spawn("firmware", firmware_line, &round, 12, KW_AFFINITY_ANY);
        wait_done(1);
        CHECK(kw_serial_flush(UART1, 10000) == KW_OK);
        set(&finished, 1);
        wait_done(1);
        CHECK(n < sizeof got - 1u);
        got[n] = '\0';
        CHECK(whole_lines(round));
    }
}

/* ---- a fault while the thread has the line --------------------------------------------------------------
 * 스레드가 라인을 점유한 동안 발생하는 결함 */
int kw_fault_hook(const kw_fault_info_t *info) { (void)info; return KW_FAULT_KILL_THREAD; }

static uint32_t crasher_has_it;

static void crasher(void *arg)
{
    (void)arg;
    CHECK(kw_serial_line_lock() == 1 && kw_serial_line_lock() == 1);
    set(&crasher_has_it, 1);
    (void)kw_thread_sleep(KW_FOREVER);
}

/* What the handler of a fault does. The thread with the line goes: one that waits gets the line, and after it the next.
 * 결함 핸들러의 동작이다. 라인을 점유하던 스레드가 종료되면 대기하던 스레드가 라인을 얻고 그 뒤에 다음 스레드가 얻는다. */
static void test_fault(void)
{
    static uint32_t round = 7;
    kw_fault_info_t f;
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        kw_thread_t *t = kw_thread_self();

        set(&crasher_has_it, 0);
        memset(&f, 0, sizeof f);
        f.vector = KW_FAULT_MEM;
        f.from_thread = f.frame_valid = 1;
        f.thread = t;                                       /* a fault of a thread that has not got the line
                                                             * 라인을 얻지 못한 스레드의 결함 */
        f.sp = (uint32_t)(uintptr_t)t->stack_base + t->stack_size - 64u;
        t = spawn("crasher", crasher, NULL, 12, KW_AFFINITY_ANY);
        UNTIL(value(&crasher_has_it) == 1u);
        CHECK(kw_fault_handle(&f, 0) == (f.thread->stack_base != NULL ? KW_FAULT_KILL_THREAD : KW_FAULT_HALT));
        if (i == 1u) {
            spawn("waits", firmware_line, &round, 12, KW_AFFINITY_ANY);
            spawn("waits", firmware_line, &round, 12, KW_AFFINITY_ANY);
            (void)kw_thread_sleep(5);
            CHECK(kw_sem_take(&done, 0) == KW_EAGAIN);      /* the line is still taken / 라인은 여전히 사용 중이다. */
        }
        f.thread = t;
        f.sp = (uint32_t)(uintptr_t)t->stack_base + t->stack_size - 64u;
        CHECK(kw_fault_handle(&f, 1) == KW_FAULT_HALT);     /* in a critical section: nothing may be touched
                                                             * 임계 구역에서는 아무것도 건드리면 안 된다. */
        CHECK(t->mutexes == 1u);
        CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD);
        CHECK(t->mutexes == 0u);
        CHECK(kw_thread_abort(t) == KW_OK && kw_thread_join(t, 2000) == KW_OK);
        if (i == 0u)
            spawn("firmware", firmware_line, &round, 12, KW_AFFINITY_ANY);
        wait_done(i == 0u ? 1 : 2);
        CHECK(strcmp(text_at(&m1), i == 0u ? "unloaded 7\r\n" : "unloaded 7\r\nunloaded 7\r\n") == 0);
    }
}

/* ---- callers that cannot wait ------------------------------------------------------------------------
 * 기다릴 수 없는 호출자 */
static uint32_t in_handler;
static int handler_lock, handler_result;

static void in_tick(void *arg)
{
    (void)arg;
    handler_lock = kw_serial_line_lock();
    handler_result = kw_printf("handler %d\n", 7);
    set(&in_handler, 1);
}

/* A thread holds the line: the handler prints all the same, and at once.
 * 스레드가 라인을 점유해도 핸들러는 즉시 출력한다. */
static void test_handler(void)
{
    kw_timer_t t;
    uint32_t key;
    int held = kw_serial_line_lock();

    CHECK(held == 1);
    kw_timer_init(&t, in_tick, NULL);
    CHECK(kw_timer_start(&t, 2, 0) == KW_OK);
    UNTIL(value(&in_handler) == 1u);
    CHECK(handler_lock == 0 && handler_result == 10);
    kw_serial_line_unlock(held);
    CHECK(strcmp(text_at(&m0), "handler 7\r\n") == 0);
    held = kw_serial_line_lock();                       /* nobody has left it closed / 아무도 라인을 잠근 채로 두지 않았다. */
    CHECK(held == 1);
    kw_serial_line_unlock(held);

    key = kw_irq_lock();
    CHECK(kw_serial_line_lock() == 0 && kw_printf("masked\n") == 7);
    kw_irq_unlock(key);
    CHECK(strcmp(text_at(&m0), "masked\r\n") == 0);
}

static void test_no_violation(void)
{
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && m0.out_lost + m1.out_lost == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_devices)
    KW_TEST(test_write_text)
    KW_TEST(test_errors)
    KW_TEST(test_console)
    KW_TEST(test_two_threads)
    KW_TEST(test_unload)
    KW_TEST(test_fault)
    KW_TEST(test_handler)
    KW_TEST(test_no_violation)
KW_TESTS_END
