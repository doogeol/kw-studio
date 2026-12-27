/* A firmware that the ROM code or a BL1 starts and that can be updated in the field: the order of the start is that of
 * doc/boot.md, and a shell on the serial port has the commands `boot` and `update`.
 *
 * It does not accept itself: `update confirm` does. A product tests itself and calls kw_update_confirm() instead.
 *
 * Which storage device holds the boot slots stands in the devicetree of the board: this file is the same for all of them.
 * ROM 코드나 BL1이 시작하고 현장에서 업데이트할 수 있는 펌웨어다. doc/boot.md 순서로 시작하며 직렬 포트의 셸에 `boot`와
 * `update` 명령이 있다. 스스로 확정하지 않으므로 `update confirm`으로 확정한다. 제품에서는 자체 검사 뒤 kw_update_confirm()을
 * 호출한다. 부팅 slot을 담은 저장 장치는 보드 devicetree에 지정하므로 이 파일은 모든 보드에서 같다. */
#include "devicetree_generated.h"
#include <kw/boot.h>
#include <kw/console.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_shell.h>
#include <kw/serial_shell.h>
#include <kw/update.h>

#define PRIO (KW_PRIO_LOWEST / 2)

static kw_shell_t shell;
static kw_thread_t start_thread;
/* The updater writes a block of storage from either stack: an eMMC call that has to initialise the device again needs 640 bytes.
 * 업데이터는 두 스택 중 어느 쪽에서도 저장 장치에 블록을 쓴다. 장치를 다시 초기화해야 하는 eMMC 호출에는 640바이트가 필요하다. */
static uint32_t start_stack[2048 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));
static uint32_t shell_stack[2048 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

/* For a debugger.
 * 디버거용이다. */
KW_USED int boot_shell_devices;         /* of kw_dev_init(1): how many devices failed, or KW_EBUSY; absent ones are
                                         * not counted, kw_dev_error() has the error of each
                                         * kw_dev_init(1)의 반환값으로 실패한 장치 수 또는 KW_EBUSY다. 없는 장치는
                                         * 세지 않으며 장치별 오류는 kw_dev_error()로 확인한다. */
KW_USED int boot_shell_update;          /* KW_OK, or why there is no update / KW_OK 또는 업데이트가 없는 이유 */

static void start(void *arg)
{
    static kw_shell_io_t io;

    (void)arg;
    boot_shell_devices = kw_dev_init(1);        /* storage. A device that fails does not keep the shell away
                                                 * 저장 장치다. 장치가 실패해도 셸은 실행한다. */
    boot_shell_update = kw_update_init();       /* a trial that came back is written down here
                                                 * 시험 시작 후 돌아온 사실을 여기에 기록한다. */
    if (kw_update_shell_init(NULL) != KW_OK || kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK)
        kw_fatal_hook(2, NULL);
    kw_shell_init(&shell, &io);
    kw_shell_printf(&shell, "devices %d, update %d, result %d, trial %d, cores %u\nkw> ", boot_shell_devices, boot_shell_update,
                    (int)kw_update_result(), kw_boot_trial_pending(), kw_cores_online());
    if (kw_shell_start(&shell, shell_stack, sizeof shell_stack, PRIO) != KW_OK)
        kw_fatal_hook(2, NULL);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);               /* the console, and what it needs / 콘솔과 그 동작에 필요한 항목 */
    kw_console_puts("kw-rtos boot_shell\n");
    if (kw_thread_create(&start_thread, "start", start, NULL, start_stack, sizeof start_stack, PRIO, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &start_thread);
    (void)kw_arch_start_secondaries();  /* a core that does not answer is left out / 응답하지 않는 코어는 제외한다. */
    kw_kernel_start();                  /* never returns / 반환하지 않는다 */
    return 0;
}
