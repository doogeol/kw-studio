#include "devicetree_generated.h"
#include <kw/boot.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/serial_shell.h>
#include <kw/update.h>

static kw_thread_t init_thread;
static kw_shell_t shell;
static kw_shell_io_t io;
static uint32_t init_stack[512] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));
static uint32_t shell_stack[512] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

static void inspect(void *arg)
{
    (void)arg;
    const struct kw_boot_info *info = kw_boot_info();
    int devices = kw_dev_init(1);
    int update = kw_update_init();

    if (kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK)
        kw_fatal_hook(2, NULL);
    kw_shell_init(&shell, &io);
    if (info)
        kw_shell_printf(&shell, "BL1=%u FW=%u how=%u\n", (unsigned)info->bl1_slot,
                        (unsigned)info->fw_slot, (unsigned)info->fw_how);
    kw_shell_printf(&shell, "장치=%d 갱신=%d 결과=%d\nkw> ", devices, update, (int)kw_update_result());

    /* 시험 부팅을 여기서 바로 확정하지 않는다. 시험기가 셸로 명령을 보낸다. */
    if (kw_update_shell_init(NULL) != KW_OK ||
        kw_shell_start(&shell, shell_stack, sizeof shell_stack, 4) != KW_OK)
        kw_fatal_hook(2, NULL);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);
    if (kw_thread_create(&init_thread, "inspect", inspect, NULL, init_stack, sizeof init_stack,
                         3, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, NULL);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
