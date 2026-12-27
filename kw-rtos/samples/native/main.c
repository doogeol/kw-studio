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

static void start_shell(void)
{
    kw_shell_io_t io;

    if (kw_mod_init(module_ram, sizeof module_ram) != KW_OK || kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK)
        return;
    kw_shell_init(&shell, &io);
    (void)kw_mod_shell_init(NULL);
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
