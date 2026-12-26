/* A firmware that the ROM code or a BL1 starts and that can be updated in the field: the order of the start is that of
 * doc/boot.md, and a shell on the serial port has the commands `boot` and `update`.
 *
 * It does not accept itself: `update confirm` does. A product tests itself and calls kw_update_confirm() instead.
 *
 * Which storage device holds the boot slots stands in the devicetree of the board: this file is the same for all of them. */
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
/* The updater writes a block of storage from either stack: an eMMC call that has to initialise the device again needs 640 bytes. */
static uint32_t start_stack[2048 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));
static uint32_t shell_stack[2048 / 4] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

/* For a debugger. */
KW_USED int boot_shell_devices;         /* the first error of a device, or 0 */
KW_USED int boot_shell_update;          /* KW_OK, or why there is no update */

static void start(void *arg)
{
    static kw_shell_io_t io;

    (void)arg;
    boot_shell_devices = kw_dev_init(1);        /* storage. A device that fails does not keep the shell away */
    boot_shell_update = kw_update_init();       /* a trial that came back is written down here */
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
    (void)kw_dev_init(0);               /* the console, and what it needs */
    kw_console_puts("kw-rtos boot_shell\n");
    if (kw_thread_create(&start_thread, "start", start, NULL, start_stack, sizeof start_stack, PRIO, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &start_thread);
    (void)kw_arch_start_secondaries();  /* a core that does not answer is left out */
    kw_kernel_start();                  /* never returns */
    return 0;
}
