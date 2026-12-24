/* Host test: a shell over the model UART (kw/serial_shell.h). The tests of tests/subsys/shell run here a second time with
 * their checks as they are: only the way of a character to the shell and back is replaced. */
#include "serial_bench.h"
#include <kw/kw_shell.h>
#include <kw/serial_shell.h>

static struct xuart_model m0;

static void uart_type(const char *text, uint32_t len);
static void uart_shell_init(kw_shell_t *sh, const kw_shell_io_t *io);
static int uart_sleep(uint32_t ticks);
static void test_shell_suspend(void);
static void test_line_from_two(void);
static void test_no_violation(void);

#undef KW_TESTS_BEGIN
#undef KW_TESTS_END
#define KW_TESTS_BEGIN const struct kw_test kw_tests[] = { KW_TEST(test_shell_suspend) KW_TEST(test_line_from_two)
#define KW_TESTS_END   KW_TEST(test_no_violation) }; const unsigned kw_ntests = sizeof(kw_tests) / sizeof(kw_tests[0]);

#define kw_pipe_init(p, b, n)             ((void)(p), (void)(b))
#define kw_pipe_write(p, text, len, wait) uart_type(text, len)
#define kw_thread_sleep(ticks)            uart_sleep(ticks)
#define kw_shell_init(sh, io)             uart_shell_init(sh, io)
#include "../../subsys/shell/test_shell.c"
#undef kw_pipe_init
#undef kw_pipe_write
#undef kw_thread_sleep
#undef kw_shell_init

void kw_test_boot(void)
{
    static struct kw_sim_region r;

    uclk_hz[0] = 64000000u;                     /* 4 Mbaud: the tests above wait for eight ticks */
    kw_sim_bus_reset();
    place(&m0, &r, &kw_sim_host_env, KW_DT_UART0_REG_BASE,
          (struct kw_sim_model_cfg){ .irq = { KW_DT_UART0_IRQ }, .param = { 16, 0, 0, 64000000u }, .link = { &uclk_on } }, "uart0");
    CHECK(kw_dev_init(0) == 0);
}

static void uart_type(const char *text, uint32_t len)
{
    uint32_t n;

    for (; len != 0u; text += n, len -= n) {
        n = room(&m0);
        n = feed(&m0, text, len < n ? len : n);
        if (n == 0u || len > 16u)
            (void)kw_thread_sleep(1);           /* the shell reads */
    }
}

static void uart_shell_init(kw_shell_t *sh, const kw_shell_io_t *io)
{
    kw_shell_io_t serial;

    if (io->getc == NULL) {                     /* a shell without input: test_shell_printf() */
        kw_shell_init(sh, io);
        return;
    }
    CHECK(kw_shell_serial_io(&serial, KW_DT_CONSOLE) == KW_OK);
    kw_shell_init(sh, &serial);
}

/* Lets the time pass and collects the output until nothing has come for some ticks. */
static int uart_sleep(uint32_t ticks)
{
    uint32_t n, quiet = 0;

    (void)kw_thread_sleep(ticks);
    while (quiet < 4u) {
        n = take(&m0, sh_out + sh_out_len, sizeof sh_out - 1u - sh_out_len);
        sh_out_len += n;
        quiet = n != 0u || !wire_idle(&m0) ? 0u : quiet + 1u;
        (void)kw_thread_sleep(1);
    }
    return KW_OK;
}

/* The shell is more urgent than the thread that suspends the system, and there is one core. */
static void test_shell_suspend(void)
{
    static kw_shell_t mine;
    kw_shell_io_t io;
    kw_tick_t t0;
    int i;

    CHECK(kw_shell_serial_io(&io, KW_DT_CONSOLE) == KW_OK);
    kw_shell_init(&mine, &io);
    CHECK(kw_shell_start(&mine, shell_stack, sizeof shell_stack, 6) == KW_OK);
    CHECK(strstr(sh_type("help\r"), "taskset") != NULL);
    for (i = 0; i < 5; i++) {
        t0 = kw_tick_get();
        CHECK(kw_pm_suspend() == KW_OK && kw_tick_get() - t0 < 1000u);
        (void)kw_thread_sleep(250);             /* the shell asks a few times and gets KW_ENODEV */
        CHECK(kw_pm_resume() == 0);
        (void)kw_thread_sleep(150);             /* longer than the pause of the adapter */
        CHECK(strstr(sh_type("echo back\r"), "\r\nback\r\n") != NULL);
    }
    CHECK(kw_thread_abort(&mine.thread) == KW_OK && kw_thread_join(&mine.thread, 2000) == KW_OK);
}

/* The characters of the shell do not fall into a line that another thread writes in one call. */
static void other_lines(void *arg)
{
    int i;

    (void)arg;
    for (i = 0; i < 100; i++)
        CHECK(kw_serial_write_atomic(KW_DT_CONSOLE, "<0123456789012345678901234567890123456789>", 42) == 42);
    (void)kw_sem_give(&done);
}

static void test_line_from_two(void)
{
    kw_shell_io_t io;
    const char *p;
    int i, whole = 0;

    CHECK(kw_shell_serial_io(&io, KW_DT_CONSOLE) == KW_OK);
    spawn("lines", other_lines, NULL, 10, KW_AFFINITY_ANY);
    sh_out_len = 0;
    for (i = 0; i < 1000; i++)
        io.putc(io.ctx, 's');
    wait_done(1);
    (void)uart_sleep(1);
    sh_out[sh_out_len] = 0;
    for (p = sh_out; (p = strchr(p, '<')) != NULL; p++)
        whole += strncmp(p, "<0123456789012345678901234567890123456789>", 42) == 0;
    CHECK(whole == 100 && sh_out_len == 100u * 42u + 1000u);
}

static void test_no_violation(void)
{
    CHECK(kw_sim_violations == 0u && m0.out_lost == 0u && kw_irq_spurious == 0u);
}
