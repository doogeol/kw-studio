/* Runs the kernel suites of the host (tests/kernel/test_*.c, unchanged) as firmware: the harness of tests/harness/kw_test.h
 * on a chip. The runner takes the number of checks and of failures from the variables.
 * 호스트의 커널 테스트 모음(tests/kernel/test_*.c)을 변경 없이 펌웨어로 실행한다. 칩에서 tests/harness/kw_test.h의 하네스
 * 역할을 한다. 실행기가 변수에서 검사 횟수와 실패 횟수를 읽는다. */
#include <stdarg.h>
#include "kw_test.h"
#include <kw/fmt.h>
#include <kw/drv_arch.h>
#include "kw_internal.h"
#include "../test_host.h"
#include "bench_timer.h"

int kw_test_checks, kw_test_failures;
kw_thread_t runner_thread;
static uint32_t runner_stack[1024];
/* The runner of the script reads these.
 * 스크립트의 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t tests_run, not_judged;

static int flush(struct kw_fmt_out *o)
{
    uint32_t i;

    for (i = 0; i < o->len; i++)
        test_putc(o->buf[i]);
    o->len = 0;
    return 0;
}

int printf(const char *format, ...)
{
    char buf[32];
    struct kw_fmt_out o = { .buf = buf, .cap = sizeof(buf), .flush = flush };
    va_list ap;
    int n;

    va_start(ap, format);
    n = kw_vfmt(&o, format, ap);
    va_end(ap);
    return n;
}

void exit(int status) { test_exit((uint32_t)status); }
char *getenv(const char *name) { (void)name; return NULL; }
char *strstr(const char *text, const char *part)
{
    for (; *text; text++)
        if (strncmp(text, part, strlen(part)) == 0)
            return (char *)(uintptr_t)text;
    return NULL;
}

__attribute__((weak)) int suite_fatal(int code) { (void)code; return 0; }

void kw_fatal_hook(int code, kw_thread_t *thread)
{
    if (suite_fatal(code))
        return;
    printf("kw_fatal_hook(%d) in %s\n", code, thread ? thread->name : "?");
    test_exit(0xF000u + (uint32_t)code);
}

/* QEMU 11.2 has no DWT: its registers read 0 and the cycle counter stands still. The checks that compare the CPU time of
 * threads cannot be judged there. On a chip with the counter, and on a QEMU that gets one, they count as every other.
 * QEMU 11.2에는 DWT가 없다. 레지스터를 읽으면 0이고 사이클 카운터는 멈춰 있어 스레드 CPU 시간을 비교하는 검사는 판정할 수
 * 없다. 카운터가 있는 칩과 카운터가 추가된 QEMU에서는 다른 검사와 똑같이 집계한다. */
static int needs_cycle_counter(const char *condition)
{
    static const char *const checks[] = { "busy.run_us > 0", "lazy.run_us < busy.run_us" };
    uint32_t i, before = kw_arch_cycles_local();

    for (i = 0; i < 100u; i++)
        __asm volatile("nop");
    for (i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
        if (strcmp(condition, checks[i]) == 0)
            return kw_arch_cycles_local() == before;
    return 0;
}

void kw_test_fail(const char *file, int line, const char *condition)
{
    if (needs_cycle_counter(condition)) {
        not_judged++;
        printf("  NOT JUDGED, no cycle counter: %s\n", condition);
        return;
    }
    (void)__atomic_add_fetch(&kw_test_failures, 1, __ATOMIC_RELAXED);
    printf("  FAIL %s:%d: %s\n", file, line, condition);
}

__attribute__((weak)) void kw_test_area_init(void) { }

/* ---- interrupts
 * 인터럽트 */
static void (*volatile isr_fn)(void *);
static void *volatile isr_arg;

void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg)
{
    CHECK(core == 0u && isr_fn == NULL);
    isr_arg = arg;
    isr_fn = fn;
    ((volatile uint32_t *)0xE000E200u)[BENCH_LIMIT_IRQ / 32u] = 1u << BENCH_LIMIT_IRQ % 32u;      /* NVIC_ISPR */
    __asm volatile("dsb\n isb" : : : "memory");
    CHECK(isr_fn == NULL);
}

void kw_irq_dispatch(uint32_t line)
{
    void (*fn)(void *) = isr_fn;

    if (line != BENCH_LIMIT_IRQ || !fn)
        test_exit(0xE0FFu);
    isr_fn = NULL;
    fn(isr_arg);
}

/* ---- the tests, one after the other
 * 테스트를 차례대로 실행한다 */
static void runner(void *arg)
{
    unsigned i;

    (void)arg;
    kw_test_area_init();
    for (i = 0; i < kw_ntests; i++) {
        int before = kw_test_failures;

        printf("%-28s", kw_tests[i].name);
        kw_tests[i].fn();
        printf(kw_test_failures == before ? "ok\n" : "FAILED\n");
        tests_run++;
    }
    CHECK(tests_run == kw_ntests);
    CHECK(kw_thread_stack_unused(&runner_thread) > 0);
    printf("%d checks, %d failures\n", kw_test_checks, kw_test_failures);
    exit(kw_test_failures ? 1 : 0);
}

int main(void);
int main(void)
{
    kw_kernel_init();
    if (kw_arch_irq_enable(BENCH_LIMIT_IRQ, BENCH_LIMIT_PRIO) != KW_OK ||
        kw_thread_create(&runner_thread, "runner", runner, NULL, runner_stack, sizeof(runner_stack), 10,
                         KW_AFFINITY_ANY) != KW_OK)
        test_exit(0xE0FEu);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
