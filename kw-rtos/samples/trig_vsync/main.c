/* kw-rtos trig_vsync: the start of the firmware. The sample itself is vsync.c. */
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include "vsync.h"

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);                       /* the console, and what it needs */
    vsync_start();
    (void)kw_arch_start_secondaries();
    kw_kernel_start();                          /* never returns */
    return 0;
}
