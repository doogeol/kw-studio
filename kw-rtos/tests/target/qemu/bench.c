/* What scripts/kwemu does from outside the chip, done by the two CMSDK timers of the chip (Arm DDI 0479D, 4.2) on QEMU:
 *
 *   timer 0  raises its line, the TEST_LINE of the programs, again and again; nobody clears its request, so the line is
 *            pending whenever the controller lets it through;
 *   timer 1  ends a program that does not end by itself after BENCH_LIMIT_MS milliseconds of the chip, with BENCH_LIMIT_CODE.
 *
 * Both start before main(). With interrupts masked for ever only the runner ends the run. */
#include <kw/kw_arch.h>
#include <kw/drv_arch.h>
#include "../test_host.h"

#ifndef BENCH_LINE_CYCLES
#define BENCH_LINE_CYCLES 700u  /* from one request of timer 0 to the next */
#endif
#ifndef BENCH_LIMIT_MS
#define BENCH_LIMIT_MS 20000u
#endif
#ifndef BENCH_LIMIT_CODE
#define BENCH_LIMIT_CODE 0xDEADu
#endif

#define REG(base, offset) (*(volatile uint32_t *)((base) + (offset)))
#define CTRL      0x0u          /* bit 0 on, bit 3 interrupt */
#define VALUE     0x4u
#define RELOAD    0x8u
#define INTCLEAR  0xCu
#define CLOCK_HZ  25000000u     /* SYSCLK in soc/mps2/soc.dtsi; KW_CFG_CPU_HZ of a test image is another number */

static void start(uint32_t base, uint32_t cycles)
{
    REG(base, CTRL) = 0;
    REG(base, INTCLEAR) = 1;
    REG(base, VALUE) = cycles;
    REG(base, RELOAD) = cycles;
    REG(base, CTRL) = 9;
}

void kw_soc_early_init(void);
void kw_soc_early_init(void)
{
    start(KW_DT_TIMER0_REG_BASE, BENCH_LINE_CYCLES);
    start(KW_DT_TIMER1_REG_BASE, CLOCK_HZ / 1000u * BENCH_LIMIT_MS);
    (void)kw_arch_irq_enable(KW_DT_TIMER1_IRQ, KW_DT_TIMER1_IRQ_PRIO);
}

#if KW_CFG_DRIVER_MODEL
int kw_soc_irq(uint32_t line)
{
    if (line == KW_DT_TIMER1_IRQ)
        test_exit(BENCH_LIMIT_CODE);
    return 0;                   /* TEST_LINE: the driver core masks and counts it */
}
#endif
