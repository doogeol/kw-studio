/* Applications of the firmware, on the first UART: samples/native/hello.c and quitter.c as they are, then what
 * kw_printf() promises about lines, buffers and text.
 * 첫 UART에서 펌웨어 애플리케이션 samples/native/hello.c와 quitter.c를 그대로 실행한 뒤 kw_printf()가 줄, 버퍼, 텍스트에 대해
 * 보장하는 동작을 시험한다. */
#include <string.h>
#include <kw/app.h>
#include <kw/drivers/serial.h>
#include "../../kernel/test_image.h"

#define LINES 40u

KW_USED volatile uint32_t failed_at, applications, in_handler;
KW_USED volatile int32_t hello_code, quitter_code;

static kw_thread_t first, printer[2];
static uint32_t first_stack[256] TEST_STACK, printer_stack[2][256] TEST_STACK;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

/* 100 characters and the line end: far more than the pieces of kw_vprint() and the hardware buffer. Threads of one priority
 * change at every tick.
 * 100자와 줄 끝을 합치면 kw_vprint()의 조각이나 하드웨어 버퍼보다 훨씬 길다. 같은 우선순위의 스레드들은 매 틱마다 교대한다. */
static void print_lines(void *arg)
{
    static const char fifty[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWX";
    uint32_t n = (uint32_t)(uintptr_t)arg, i;

    for (i = 0; i < LINES; i++)
        MUST(kw_printf("<%c%04lu%s%*s>\n", 'A' + (int)n, (unsigned long)i, fifty, 43, "") == 101);
}

/* On the work of a timer: in the handler of the tick.
 * 타이머 작업이므로 틱 핸들러 안에서 실행한다. */
static void in_tick(void *arg)
{
    (void)arg;
    if (in_handler == 0u)
        in_handler = kw_printf("handler %d\n", 1) == 10 ? 1u : 2u;
}

static int fail_put(void *ctx, const char *buf, uint32_t len)
{
    uint32_t *calls = ctx;

    (void)buf;
    return ++*calls == 2u ? KW_ETIMEOUT : (int)len;
}

static int print_to(kw_print_fn put, void *ctx, const char *fmt, ...) KW_PRINTF(3, 4);
static int print_to(kw_print_fn put, void *ctx, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = kw_vprint(put, ctx, fmt, ap);
    va_end(ap);
    return n;
}

static void first_thread(void *arg)
{
    static kw_timer_t timer;
    char b[8] = "xxxxxxx";
    uint32_t i, calls = 0;

    (void)arg;
    MUST(kw_dev_init(1) == 0);
    MUST(kw_app_result("hello") == KW_APP_RUNNING && kw_app_result("nobody") == KW_ENOENT && kw_app_result("hell") == KW_ENOENT);
    applications = (uint32_t)kw_apps_start();
    for (i = 0; i < 1000u && (kw_app_result("hello") == KW_APP_RUNNING || kw_app_result("quitter") == KW_APP_RUNNING); i++)
        (void)kw_thread_sleep(1);
    hello_code = kw_app_result("hello");
    quitter_code = kw_app_result("quitter");

    MUST(kw_snprintf(b, 4, "%d", 12345) == 5 && strcmp(b, "123") == 0 && b[4] == 'x');
    MUST(kw_snprintf(NULL, 0, "%s=%lu", "level", 42ul) == 8);
    MUST(kw_printf("a\n\n%s\n", "b") == 5);
    MUST(print_to(fail_put, &calls, "%40s%40s%40s", "", "", "") == KW_ETIMEOUT && calls == 2u);
    for (i = 0; i < 2u; i++)
        MUST(kw_thread_create(&printer[i], "printer", print_lines, (void *)(uintptr_t)i, printer_stack[i], sizeof printer_stack[i],
                              3, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < 2u; i++)
        MUST(kw_thread_join(&printer[i], KW_FOREVER) == KW_OK);
    kw_timer_init(&timer, in_tick, NULL);
    kw_timer_start(&timer, 2, 0);
    (void)kw_thread_sleep(5);
    MUST(in_handler == 1u);
    MUST(kw_printf("end: %s, %s\n", kw_err_text(KW_ENODEV), kw_err_text(5)) == 28);
    MUST(kw_serial_flush(kw_console_dev(), 1000) == KW_OK);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0);
    MUST(kw_printf("boot %x\n", 0xB007u) == 10);        /* polled, before the scheduler / 스케줄러 시작 전에 폴링한다 */
    MUST(kw_thread_create(&first, "first", first_thread, NULL, first_stack, sizeof first_stack, 1, KW_AFFINITY_ANY) == KW_OK);
    kw_kernel_start();
    return 0;
}
