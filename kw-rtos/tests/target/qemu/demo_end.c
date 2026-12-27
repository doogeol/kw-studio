/* Ends the sample smp_demo, which runs for ever, after 300 ms: the timer that ends a run (bench_timer.h).
 * 계속 실행되는 smp_demo 샘플을 실행 종료용 타이머(bench_timer.h)로 300 ms 후에 종료한다. */
#include <kw/drv_arch.h>
#include "../test_host.h"
#include "bench_timer.h"

void kw_soc_early_init(void);
void kw_soc_early_init(void)
{
    bench_timer_start(BENCH_LIMIT_BASE, 300u * 25000u);
    (void)kw_arch_irq_enable(BENCH_LIMIT_IRQ, BENCH_LIMIT_PRIO);
}

int kw_soc_irq(uint32_t line)
{
    (void)line;
    test_exit(0);
}
