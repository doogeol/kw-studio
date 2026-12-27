/* Ends the sample smp_demo, which runs for ever, after 300 ms: timer 1 of the chip (bench.c describes it).
 * 계속 실행되는 예제 smp_demo를 300 ms 후 칩의 타이머 1로 종료한다(bench.c 참조). */
#include <kw/drv_arch.h>
#include "../test_host.h"

#define TIMER1 ((volatile uint32_t *)KW_DT_TIMER1_REG_BASE)      /* CTRL, VALUE, RELOAD, INTCLEAR
     * 레지스터는 CTRL, VALUE, RELOAD, INTCLEAR다 */

void kw_soc_early_init(void);
void kw_soc_early_init(void)
{
    TIMER1[1] = 300u * 25000u;
    TIMER1[0] = 9u;
    (void)kw_arch_irq_enable(KW_DT_TIMER1_IRQ, KW_DT_TIMER1_IRQ_PRIO);
}

int kw_soc_irq(uint32_t line)
{
    (void)line;
    test_exit(0);
}
