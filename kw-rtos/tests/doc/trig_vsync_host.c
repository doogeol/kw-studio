/* The sample samples/trig_vsync on the computer: board sim, where the cores are threads of the host and nothing has a console.
 * In place of its main.c.
 * 컴퓨터에서 실행하는 samples/trig_vsync 예제다. sim 보드에서는 호스트 스레드가 코어 역할을 하고 콘솔이 없다. 예제의 main.c를
 * 대신한다. */
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>
#include <kw/fmt.h>
#include <kw/kw.h>
#include "kw_sim.h"
#include "../../samples/trig_vsync/vsync.h"

#define TICK_US 5000u           /* of the host for a tick: five times as slow, so that a busy computer loses no frame
                                 * 호스트에서 틱 하나에 걸리는 시간이다. 컴퓨터가 바빠도 프레임을 놓치지 않도록 5배 느리게
                                 * 한다. */

int kw_printf(const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vprintf(fmt, ap);
    va_end(ap);
    return n;
}

int main(void)
{
    kw_kernel_init();
    vsync_start();
    kw_sim_boot(KW_CFG_NUM_CORES);
    kw_sim_start_ticker(TICK_US);
    while (!vsync_ended())
        (void)usleep(TICK_US);
    return 0;
}
