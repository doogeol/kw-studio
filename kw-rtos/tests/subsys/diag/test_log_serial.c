/* The log, the shell stream and a third writer on one UART whose transmit ring is shorter than a line: every line arrives
 * whole. The output of the log is the one of the component, not a stand-in.
 * 한 UART에서 로그, 셸 스트림, 세 번째 쓰기 주체가 송신 링을 공유한다. 링이 한 줄보다 짧아도 모든 줄이 온전히 도착한다. 구성
 * 요소의 실제 로그 출력을 쓴다. */
#include "../../drivers/serial/serial_bench.h"
#include <kw/diag.h>
#include <kw/kw_shell.h>
#include <kw/kw_work.h>
#include <kw/log.h>
#include <kw/mline.h>
#include <kw/serial_shell.h>
#include "log_lines.h"

#define LINES 1000u
static struct xuart_model m0;
static uint32_t nl, ns, nx, bad;                        /* what has arrived / 도착한 내용 */
static kw_shell_t shell;

void kw_test_boot(void)
{
    static struct kw_sim_region r;

    uclk_hz[0] = 64000000u;
    kw_sim_bus_reset();
    place(&m0, &r, &kw_sim_host_env, KW_DT_UART0_REG_BASE,
          (struct kw_sim_model_cfg){ .irq = { KW_DT_UART0_IRQ }, .param = { 16, 0, 0, 64000000u }, .link = { &uclk_on } }, "uart0");
    CHECK(kw_diag_init() == 0 && kw_sys_workq_start() == KW_OK);
    CHECK(kw_log_can_output() == 0 && kw_log_flush() == 0);             /* the console was not probed yet
         * 아직 콘솔을 탐색하지 않았다 */
    CHECK(kw_dev_init(0) == 0 && kw_log_can_output() == 1);
}

/* None of them is ahead of the far end by more than the ring of the log holds.
 * 어느 쪽도 수신 측보다 로그 링 용량을 초과해 앞서지 않는다. */
static void logs(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < LINES; i++) {
        KW_LOG_INF("line %u of the log, longer than the ring", i);
        while (i - value(&nl) > 40u && value(&nl) <= i)
            (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

static void shell_writes(void *arg)
{
    struct kw_mline m;
    uint32_t i;

    (void)arg;
    for (i = 0; i < LINES; i++) {
        kw_mline_begin(&m, 'S');
        kw_mline_hex(&m, i);
        kw_mline_str(&m, "a line of the shell", 40);
        kw_shell_write(&shell, m.buf, kw_mline_end(&m));
    }
    (void)kw_sem_give(&done);
}

static void requests(void *arg)
{
    struct kw_mline m;
    uint32_t i;

    (void)arg;
    for (i = 0; i < LINES; i++) {
        kw_mline_begin(&m, 'X');
        kw_mline_hex(&m, i);
        kw_mline_hex(&m, 128);
        (void)kw_serial_write_atomic(KW_DT_CONSOLE, m.buf, kw_mline_end(&m));
    }
    (void)kw_sem_give(&done);
}

static void arrived(const char *line, uint32_t len)
{
    const char *start = strstr(line, "$K");                 /* the greeting and the prompt of the shell stand in front of it
                                                             * 셸 인사말과 프롬프트가 그 앞에 있다 */
    struct log_seen s;

    if (start == NULL)
        return;
    s = log_read(start, len - (uint32_t)(start - line));
    if (s.type == 'L' && s.n == 5u && s.v[4] == KW_LOG_FMT_BOOT)
        return;
    if (s.type == 'L' && s.v[2] == nl)
        (void)add(&nl, 1);
    else if (s.type == 'S' && s.v[0] == ns)
        ns++;
    else if (s.type == 'X' && s.v[0] == nx)
        nx++;
    else
        bad++;
}

static void test_log_serial(void)
{
    static char line[256];
    uint32_t len = 0, quiet = 0;
    kw_shell_io_t io;

    CHECK(kw_shell_serial_io(&io, KW_DT_CONSOLE) == KW_OK);
    kw_shell_init(&shell, &io);
    spawn("log", logs, NULL, 11, KW_AFFINITY_ANY);
    spawn("shell", shell_writes, NULL, 11, KW_AFFINITY_ANY);
    spawn("xfer", requests, NULL, 11, KW_AFFINITY_ANY);
    while (nl + ns + nx < 3u * LINES && quiet < 5000u) {
        if (take(&m0, line + len, 1) == 0u) {
            quiet++;
            (void)kw_thread_sleep(1);
            continue;
        }
        quiet = 0;
        if (line[len++] == '\n' || len == sizeof(line) - 1u) {
            line[len] = '\0';
            arrived(line, len);
            len = 0;
        }
    }
    CHECK(nl == LINES && ns == LINES && nx == LINES && bad == 0);
    wait_done(3);
    CHECK(kw_sim_violations == 0u && m0.out_lost == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_log_serial)
KW_TESTS_END
