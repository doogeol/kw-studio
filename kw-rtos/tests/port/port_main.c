/* Start of the conformance images on a chip, and their console. */
#include "port.h"
#include <kw/console.h>
#include <kw/kw_fault.h>
#include "probe.h"

#ifdef PORT_PROBED                      /* the image that "kw port check" compares with the contract */
static volatile unsigned uses_seen;
#endif
static kw_thread_t main_thread;
static uint32_t main_stack[PORT_STACK / 4];
uintptr_t port_boot_sp;

int port_write(const char *text, uint32_t len)
{
#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)
    return kw_serial_write_atomic(KW_DT_CONSOLE, text, len) == (int)len;
#else                                   /* no console: a debugger may still look at the results */
    (void)text;
    (void)len;
    return 0;
#endif
}

/* A thread that faults ends. Whether that was wanted is checked when its item is over. */
int kw_fault_hook(const kw_fault_info_t *info)
{
    return info->recoverable != 0u ? KW_FAULT_KILL_THREAD : KW_FAULT_HALT;
}

static void main_entry(void *arg)
{
    (void)arg;
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_init(1);               /* a device that fails has an item that finds it */
#endif
    port_run();
    for (;;)
        (void)kw_thread_sleep(KW_MS(1000));
}

int main(void)
{
#ifdef PORT_PROBED
    unsigned i;

    for (i = 0; i < kw_port_use_count; i++)     /* the table stays in the image; nothing calls its functions */
        uses_seen += kw_port_uses[i] != 0;
#endif
#if defined(__riscv)
    __asm__ volatile("mv %0, sp" : "=r"(port_boot_sp));
#else
    __asm__ volatile("mov %0, sp" : "=r"(port_boot_sp));
#endif
    kw_kernel_init();
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_init(0);
#endif
    /* More urgent than every item, so that one which never lets go of its core still ends at its time limit. On
     * core 0, which works before the others do. */
    if (kw_thread_create(&main_thread, "port", main_entry, NULL, main_stack, sizeof main_stack, 1, KW_CORE(0)) != KW_OK)
        kw_fatal_hook(2, &main_thread);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
