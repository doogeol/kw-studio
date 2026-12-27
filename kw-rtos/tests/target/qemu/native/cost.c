/* What the print functions cost above kw_serial_write(): instructions and stack. The runner lets every instruction take
 * 1 ns (shift=0); timer 0 of the chip counts 25 MHz, so 40 instructions per count.
 * 출력 함수가 kw_serial_write() 외에 더 쓰는 명령어와 스택을 측정한다. 실행기는 명령어마다 1 ns를 배정하고(shift=0) 칩의
 * 타이머 0은 25 MHz로 세므로 한 카운트당 40명령어다. */
#include <kw/app.h>
#include <kw/drivers/serial.h>
#include "../../kernel/test_image.h"

#define TIMER0(offset) (*(volatile uint32_t *)(KW_DT_TIMER0_REG_BASE + (offset)))
#define ROUNDS 200u

enum { NOPS, PRINT_NUMBER, PRINT_TEXT, PRINT_LONG, BUFFER_NUMBER, BUFFER_TEXT, LINE_LOCK, COSTS };
KW_USED volatile uint32_t insns[COSTS], stack_print, stack_thread;

static kw_thread_t main_t, probe;
static uint32_t main_stack[256] TEST_STACK, probe_stack[256] TEST_STACK;
static char text[64];

FATAL_ENDS_THE_RUN

/* The line of timer 0, which stays silent: a line without a driver needs this function.
 * 타이머 0의 라인은 인터럽트를 발생시키지 않는다. 드라이버가 없는 라인에는 이 함수가 필요하다. */
int kw_soc_irq(uint32_t line) { (void)line; return 0; }

static uint32_t now(void) { return ~TIMER0(4u); }

static __attribute__((noinline)) int empty(void) { __asm__ volatile(""); return 0; }
static __attribute__((noinline)) int nops(void) { __asm__ volatile(".rept 200\n nop\n .endr"); return 0; }

/* Instructions of ROUNDS times `call`.
 * `call`을 ROUNDS번 실행한 명령어 수. */
#define TIMES(call) (__extension__({ \
        uint32_t t0_ = now(), i_; \
        for (i_ = 0; i_ < ROUNDS; i_++) \
            (void)(call); \
        (now() - t0_) * 40u; }))
#define MEASURE(what, call, below) insns[what] = (TIMES(call) - (below)) / ROUNDS

static void stack_of_write(void *arg) { (void)kw_serial_write(arg, "12345", 5); }
static void stack_of_print(void *arg) { (void)kw_serial_printf(arg, "%d\n", 12345); }

/* Bytes of stack that a thread needs which calls fn() once.
 * fn()을 한 번 호출하는 스레드에 필요한 스택 바이트 수. */
static uint32_t stack_of(void (*fn)(void *))
{
    if (kw_thread_create(&probe, "probe", fn, (void *)(uintptr_t)kw_console_dev(), probe_stack, sizeof probe_stack, 0,
                         KW_AFFINITY_ANY) != KW_OK || kw_thread_join(&probe, KW_FOREVER) != KW_OK)
        finish(__LINE__);
    return (uint32_t)sizeof probe_stack - kw_thread_stack_unused(&probe);
}

static void measure(void *arg)
{
    const struct kw_device *con = kw_console_dev();
    uint32_t loop, five, two, six;
    volatile int v = 12345;

    (void)arg;
    if (kw_dev_init(1) != 0)
        finish(__LINE__);
    TIMER0(0u) = 0;
    TIMER0(8u) = 0xFFFFFFFFu;
    TIMER0(4u) = 0xFFFFFFFFu;
    TIMER0(0u) = 1u;
    loop = TIMES(empty());
    MEASURE(NOPS, nops(), loop);
    five = TIMES(kw_serial_write(con, "12345", 5));
    six = TIMES(kw_serial_write(con, "hello", 5));
    two = TIMES(kw_serial_write(con, "\r\n", 2));
    MEASURE(PRINT_NUMBER, kw_printf("%d\n", v), five + two - loop);
    MEASURE(PRINT_TEXT, kw_printf("hello\n"), six + two - loop);
    MEASURE(PRINT_LONG, kw_printf("%s: %d argument(s), up %lu ms %08lx\n", "hello", 2, 123456ul, 0xBEEFul), loop);
    MEASURE(BUFFER_NUMBER, kw_snprintf(text, sizeof text, "%d", v), loop);
    MEASURE(BUFFER_TEXT, kw_snprintf(text, sizeof text, "%s=%lu", "level", 42ul), loop);
    MEASURE(LINE_LOCK, (kw_serial_line_unlock(kw_serial_line_lock()), 0), loop);
    stack_thread = stack_of(stack_of_print);
    stack_print = stack_thread - stack_of(stack_of_write);
    if (kw_serial_flush(con, 1000) != KW_OK)
        finish(__LINE__);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0 || kw_thread_create(&main_t, "measure", measure, NULL, main_stack, sizeof main_stack, 1,
                                                KW_AFFINITY_ANY) != KW_OK)
        finish(__LINE__);
    kw_kernel_start();
    return 0;
}
