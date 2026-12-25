/* The conformance image. STAND-IN: it starts the kernel on every core and runs no item yet; the linker and the static check
 * (kw port check) see the whole port already. */
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include "probe.h"

static kw_thread_t main_thread;
static uint32_t main_stack[128];
static volatile unsigned uses_seen;

static void main_entry(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_thread_sleep(KW_MS(1000));
}

int main(void)
{
    unsigned i;

    for (i = 0; i < kw_port_use_count; i++)     /* the table stays in the image; nothing calls its functions */
        uses_seen += kw_port_uses[i] != 0;
    kw_kernel_init();
    if (kw_thread_create(&main_thread, "port", main_entry, NULL, main_stack, sizeof main_stack, 2, KW_AFFINITY_ANY) != KW_OK)
        kw_fatal_hook(2, &main_thread);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
