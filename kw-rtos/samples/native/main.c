/* The firmware around the applications: brings the devices up and starts every KW_APP() of the image. An application needs
 * nothing of this file. With KW_CFG_MODULES=1 it also runs a shell on the console that loads program files: insmod, load,
 * run (kw/kw_module.h).
 * 애플리케이션을 위한 펌웨어다. 장치를 시작하고 이미지의 모든 KW_APP()을 실행한다. 애플리케이션은 이 파일에 의존하지 않는다.
 * KW_CFG_MODULES=1이면 콘솔에서 프로그램 파일을 로드하는 셸도 실행한다. 명령은 insmod, load, run이다(kw/kw_module.h). */
#include <kw/app.h>
#include <kw/console.h>
#include <kw/kw_fault.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>
#include <kw/kw_ipi.h>
#include <kw/serial_shell.h>
#endif

#define FIRST_PRIO 1u

static kw_thread_t first;
static uint32_t first_stack[256];

#if KW_CFG_MODULES && defined(KW_DT_CONSOLE)
static uint8_t module_ram[16 * 1024] __attribute__((aligned(8)));       /* programs with their data and stacks
     * 프로그램과 해당 데이터 및 스택 */
static kw_shell_t shell;
static uint32_t shell_stack[512];

#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1 && defined(KW_DT_EMU_CONSOLE_IRQ)
/* Show the compiled routing, including lines with no device attached.
 * 장치가 연결되지 않은 라인까지 포함해 빌드에 적용된 배정을 표시한다. */
static int cmd_irqs(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t line, cpu;

    (void)argc;
    (void)argv;
#if KW_IPI_PACKETS
    kw_shell_printf(sh, "Global tick CPU %u, console IRQ %u, IPI %u-%u\n",
                    KW_CFG_TICK_CORE, KW_DT_EMU_CONSOLE_IRQ, KW_DT_IPI_IRQ, KW_DT_IPI_IRQ + KW_CFG_NUM_CORES - 1u);
    kw_shell_printf(sh, "Connected console IRQ %u on CPU %u\n",
                    KW_DT_EMU_CONSOLE_IRQ, kw_board_irq_core(KW_DT_EMU_CONSOLE_IRQ));
    kw_shell_puts(sh, "CPU  IPI  ASSIGNED DEVICE IRQs (including unused lines)\n");
    for (cpu = 0; cpu < KW_CFG_NUM_CORES; cpu++) {
        kw_shell_printf(sh, "%3u  %3u ", cpu, KW_DT_IPI_IRQ + cpu);
        for (line = 0; line < KW_DT_IPI_IRQ; line++)
            if (kw_board_irq_core(line) == cpu)
                kw_shell_printf(sh, " %u", line);
        kw_shell_puts(sh, "\n");
    }
    kw_shell_puts(sh, "CPU   REQ MERGED PEAK FULL STALE QUEUED WOKEN CALLS IPI_ASSERT\n");
    for (cpu = 0; cpu < KW_CFG_NUM_CORES; cpu++) {
        kw_ipi_stats_t s;
        if (kw_ipi_get_stats(cpu, &s) != KW_OK)
            return KW_EINVAL;
        kw_shell_printf(sh, "%3u %5u %6u %4u %4u %5u %6u %5u %5u %4u\n", cpu, s.accepted,
                        s.merged, s.high_water, s.full, s.stale, s.depth, s.delivered, s.calls, s.assertions);
    }
#else
    kw_shell_printf(sh, "Global tick CPU %u, console IRQ %u, IPI %u per CPU\n",
                    KW_CFG_TICK_CORE, KW_DT_EMU_CONSOLE_IRQ, KW_DT_IPI_IRQ);
    kw_shell_puts(sh, "CPU  ASSIGNED IRQs\n");
    for (cpu = 0; cpu < KW_CFG_NUM_CORES; cpu++) {
        kw_shell_printf(sh, "%3u ", cpu);
        for (line = 0; line < KW_ARCH_NUM_IRQS; line++)
            if (line != KW_DT_IPI_IRQ && kw_board_irq_core(line) == cpu)
                kw_shell_printf(sh, " %u", line);
        kw_shell_puts(sh, "\n");
    }
#endif
    return KW_OK;
}

static kw_shell_cmd_t irqs = { "irqs", "show IRQ assignments", cmd_irqs, NULL };
#endif

static void start_shell(void)
{
    kw_shell_io_t io;

    if (kw_mod_init(module_ram, sizeof module_ram) != KW_OK || kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK)
        return;
    kw_shell_init(&shell, &io);
    (void)kw_mod_shell_init(NULL);
#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1 && defined(KW_DT_EMU_CONSOLE_IRQ)
    (void)kw_shell_register(&irqs);
#endif
    (void)kw_shell_start(&shell, shell_stack, sizeof shell_stack, KW_PRIO_LOWEST / 2);
}
#else
static void start_shell(void) { }
#endif

static void first_thread(void *arg)
{
    int r;

    (void)arg;
    (void)kw_dev_init(1);                   /* the devices that are not there since kw_dev_init(0)
                                             * kw_dev_init(0) 때부터 준비된 장치 외의 장치 */
    r = kw_apps_start();
    if (r < 0)
        (void)kw_printf("applications: %s\n", kw_err_text(r));
    start_shell();
}

#ifdef KW_DT_CONSOLE
/* An application that crashed ends, and the others go on.
 * 비정상 종료된 애플리케이션만 끝나고 나머지는 계속 실행한다. */
int kw_fault_hook(const kw_fault_info_t *info)
{
    kw_fault_print(info, kw_console_fault_putc, NULL);
    kw_console_fault_end();
    return KW_FAULT_KILL_THREAD;
}
#endif

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);                   /* the console, and what it needs / 콘솔과 그 동작에 필요한 항목 */
    if (kw_thread_create(&first, "first", first_thread, NULL, first_stack, sizeof first_stack, FIRST_PRIO,
                         KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &first);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
