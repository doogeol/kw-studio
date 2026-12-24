/* An updatable firmware for the virtual chip of the boot contract (virtual_chip.overlay.dts): the image file that is started by
 * finished files of the ROM code and of a BL1 in a simulator outside of this tree. Nothing in this tree runs it. It has the
 * shell with the commands boot and update on the UART; "update confirm" is the line that accepts what runs. The order at the
 * start is that of doc/boot.md.
 *
 * No loader of the contract sends anything on the UART after its jump, and this image says nothing before the other core is on
 * its way: the simulator tells the two apart by that. */
#include "kw_internal.h"
#include <kw/boot.h>
#include <kw/device.h>
#include <kw/kw_shell.h>
#include <kw/update.h>

/* The invented UART: +0 data, +4 status (bit 0 a byte was received, bit 1 the transmitter is empty), +8 divider, +C control
 * (bit 0 transmitter, bit 1 receiver on). */
#define UART(off)    (*(volatile uint32_t *)(0x40030000u + (off)))
#define EMMC_LINE    4u
#define NVIC_PEND    (*(volatile uint32_t *)0xE000E200u)
#define VC_STACK     __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)))

static kw_shell_t sh;
static kw_thread_t start_thread, line_thread;
static uint32_t start_stack[512] VC_STACK, line_stack[128] VC_STACK, sh_stack[512] VC_STACK;

static void put(void *ctx, char c)
{
    (void)ctx;
    while (!(UART(4) & 2u)) { }
    UART(0) = (uint8_t)c;
}
static void say(const char *text)
{
    while (*text != 0)
        put(NULL, *text++);
}
static int get(void *ctx, uint32_t timeout)
{
    uint32_t waited = 0;

    (void)ctx;
    while (!(UART(4) & 1u)) {
        if (timeout != KW_FOREVER && waited++ >= timeout)
            return KW_ETIMEOUT;
        (void)kw_thread_sleep(1);
    }
    return (int)(UART(0) & 0xFFu);
}

/* A breakpoint without a debugger is a fault, which the simulator reports. */
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)code;
    (void)thread;
    for (;;)
        __asm volatile ("udf #0");
}

/* The line that the eMMC host would raise: whenever nobody else runs, its handler looks at the host. */
static void line(void *arg)
{
    (void)arg;
    for (;;)
        NVIC_PEND = 1u << EMMC_LINE;
}

static void start(void *arg)
{
    static const kw_shell_io_t io = { get, put, NULL };
    int r = kw_dev_init(1);

    (void)arg;
    if (r == 0)
        r = kw_update_init();
    if (kw_update_shell_init(NULL) != KW_OK)
        kw_fatal_hook(0, NULL);
    kw_shell_init(&sh, &io);
    kw_shell_printf(&sh, "init %d, result %d, trial %d\nkw> ", r, (int)kw_update_result(), kw_boot_trial_pending());
    /* Nobody can tell the other core that it has work: every thread stays here. This one is more urgent than the shell. */
    if (kw_shell_start(&sh, sh_stack, sizeof sh_stack, 6) != KW_OK || kw_thread_set_affinity(&sh.thread, KW_CORE(0)) != KW_OK)
        kw_fatal_hook(0, NULL);
}

int main(void)
{
    UART(8) = (KW_CFG_CPU_HZ + 57600u) / 115200u;
    UART(0xC) = 3u;
    kw_kernel_init();
    if (kw_dev_init(0) != 0 ||
        kw_thread_create(&start_thread, "start", start, NULL, start_stack, sizeof start_stack, 5, KW_CORE(0)) != KW_OK ||
        kw_thread_create(&line_thread, "line", line, NULL, line_stack, sizeof line_stack, 14, KW_CORE(0)) != KW_OK)
        kw_fatal_hook(0, NULL);
    (void)kw_arch_start_secondaries();
    say("\r\nkw-rtos on the virtual chip\r\n");             /* long enough to see the other core before the kernel lets it go */
    kw_kernel_start();
    return 0;
}
