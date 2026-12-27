/* The console and the driver of the UART on the chip that they are made for: polled output at boot, output and input
 * through interrupts and rings, both directions at once, flush, suspend and resume, and the record of a fault printed by
 * its handler. The runner feeds INPUT into the UART and compares what comes out of it.
 * 대상 칩에서 콘솔과 UART 드라이버를 시험한다. 부팅 시 폴링 출력, 인터럽트와 링 버퍼를 통한 입출력, 동시 송수신, flush,
 * suspend와 resume, 폴트 핸들러가 출력하는 폴트 기록을 확인한다. 실행기는 UART에 INPUT을 넣고 출력을 비교한다. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/drivers/serial.h>
#include <kw/kw_fault.h>
#include "uart_input.h"

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, others, echoed;

static kw_thread_t tmain, tother, tbad;
static uint32_t smain[320], sother[96], sbad[128];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

int kw_fault_hook(const kw_fault_info_t *f)
{
    kw_fault_print(f, kw_console_fault_putc, NULL);
    kw_console_fault_end();
    return KW_FAULT_KILL_THREAD;
}

static void bad_thread(void *arg)
{
    (void)arg;
    TEST_CRASH();
}

static void other(void *arg)
{
    (void)arg;
    for (;;)
        others++;
}

static void write_line(uint32_t n)
{
    char line[] = "line 00\n";

    line[5] = (char)('0' + n / 10u);
    line[6] = (char)('0' + n % 10u);
    MUST(kw_serial_write(KW_DT_CONSOLE, line, 8) == 8);
}

static void main_thread(void *arg)
{
    struct kw_uart_stats st;
    uint8_t b[16];
    uint32_t i, before = others;
    int n;

    (void)arg;
    for (i = 0; i < 40u; i++)
        write_line(i);
    MUST(kw_serial_flush(KW_DT_CONSOLE, 1000) == KW_OK);
    MUST(others != before || UART_SENDS_AT_ONCE);       /* the flush has blocked / flush가 블로킹됐다 */
    do {                                        /* what comes in goes out again / 들어온 내용을 그대로 다시 보낸다 */
        n = kw_serial_read(KW_DT_CONSOLE, b, sizeof(b), 2000);
        MUST(n > 0 && kw_serial_write(KW_DT_CONSOLE, b, (uint32_t)n) == n);
        echoed += (uint32_t)n;
    } while (b[n - 1] != '\n');
    MUST(kw_pm_suspend() == KW_OK && kw_serial_write(KW_DT_CONSOLE, "no", 2) == KW_ENODEV && kw_pm_resume() == 0);
    MUST(kw_serial_write(KW_DT_CONSOLE, "again\n", 6) == 6);
    MUST(kw_thread_create(&tbad, "crash", bad_thread, NULL, sbad, sizeof(sbad), 3, KW_AFFINITY_ANY) == KW_OK);
    MUST(kw_thread_join(&tbad, 5000) == KW_OK && kw_fault_count == 1u);
    MUST(kw_serial_write(KW_DT_CONSOLE, "end\n", 4) == 4 && kw_serial_flush(KW_DT_CONSOLE, 1000) == KW_OK);
    MUST(kw_serial_get_stats(KW_DT_CONSOLE, &st) == KW_OK && st.rx_overruns == 0u && st.rx_dropped == 0u && st.rx_errors == 0u);
    MUST(kw_irq_spurious == 0u);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0 && kw_dev_is_ready(KW_DT_CONSOLE));
    uart_input_wait();
    kw_console_puts("boot\n");
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tother, "other", other, NULL, sother, sizeof(sother), 6, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
