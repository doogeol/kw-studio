/* kw-rtos trig_vsync: the start of the firmware. The sample itself is vsync.c.
 * kw-rtos trig_vsync 펌웨어의 시작 부분이다. 샘플 본문은 vsync.c다. */
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include "vsync.h"

int main(void)
{
    kw_kernel_init();
    (void)kw_dev_init(0);                       /* the console, and what it needs / 콘솔과 그 동작에 필요한 항목 */
    vsync_start();
    (void)kw_arch_start_secondaries();
    kw_kernel_start();                          /* never returns / 반환하지 않는다 */
    return 0;
}
