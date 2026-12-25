/* A firmware with a device of every class: what a complete set of drivers costs, and what a module may call of it. It has no
 * work of its own. Built without the driver model, too: then no line here changes, and no driver is left. */
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/storage.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>
#endif

static kw_thread_t thread;
static uint32_t stack[256];
#if KW_CFG_MODULES
static uint8_t arena[4096] __attribute__((aligned(8)));
#endif

static void first(void *arg)
{
    (void)arg;
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_init(1);
#endif
#if KW_CFG_MODULES
    if (kw_mod_init(arena, sizeof arena) == KW_OK)
        (void)kw_mod_load(arena, 0, 0, NULL);   /* no file; but only an image that loads modules keeps the table for them */
#endif
    kw_console_puts("ready\n");
    (void)kw_storage_sync_all();
}

int main(void);
int main(void)
{
    kw_kernel_init();
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_init(0);
#endif
    (void)kw_thread_create(&thread, "first", first, NULL, stack, sizeof stack, 1, KW_AFFINITY_ANY);
    kw_kernel_start();
    return 0;
}
