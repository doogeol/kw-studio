/* The two timers of the chip that belong to the test programs, whatever kind they are: an interrupt every `cycles` counts of
 * 25 MHz. A request stays until somebody clears it.
 *
 *   BENCH_LINE_*   the timer whose line is the TEST_LINE of the programs
 *   BENCH_LIMIT_*  the one that ends a run */
#ifndef BENCH_TIMER_H
#define BENCH_TIMER_H

#include <kw/kw_arch.h>
#include "devicetree_generated.h"

#define BENCH_CLOCK_HZ 25000000u

#ifdef KW_DT_TIM2_REG_BASE
/* STM32F2 (ST RM0033, TIM2 to TIM5), as QEMU has them: they count 1 GHz there, whatever the clock tree says. The line is a pulse
 * at every overflow there, a level on the chip. */
#define BENCH_LINE_BASE  KW_DT_TIM2_REG_BASE
#define BENCH_LINE_IRQ   KW_DT_TIM2_IRQ
#define BENCH_LIMIT_BASE KW_DT_TIM5_REG_BASE    /* 32 bits wide, as TIM2 is */
#define BENCH_LIMIT_IRQ  KW_DT_TIM5_IRQ
#define BENCH_LIMIT_PRIO KW_DT_TIM5_IRQ_PRIO
static inline void bench_timer_start(uint32_t base, uint32_t cycles)
{
    volatile uint32_t *tim = (volatile uint32_t *)base;

    tim[0x00 / 4] = 0;                          /* CR1 */
    tim[0x28 / 4] = 1000000000u / BENCH_CLOCK_HZ - 1u;      /* PSC */
    tim[0x2C / 4] = cycles - 1u;                /* ARR */
    tim[0x14 / 4] = 1u;                         /* EGR.UG: takes both, and counts from 0 */
    tim[0x10 / 4] = 0;                          /* SR */
    tim[0x0C / 4] = 1u;                         /* DIER.UIE */
    tim[0x00 / 4] = 1u;                         /* CR1.CEN */
}
#else
/* The timers of Arm's CMSDK (Arm DDI 0479D, 4.2). */
#define BENCH_LINE_BASE  KW_DT_TIMER0_REG_BASE
#define BENCH_LINE_IRQ   KW_DT_TIMER0_IRQ
#define BENCH_LIMIT_BASE KW_DT_TIMER1_REG_BASE
#define BENCH_LIMIT_IRQ  KW_DT_TIMER1_IRQ
#define BENCH_LIMIT_PRIO KW_DT_TIMER1_IRQ_PRIO
static inline void bench_timer_start(uint32_t base, uint32_t cycles)
{
    volatile uint32_t *timer = (volatile uint32_t *)base;   /* CTRL, VALUE, RELOAD, INTCLEAR */

    timer[0] = 0;
    timer[3] = 1;
    timer[1] = cycles;
    timer[2] = cycles;
    timer[0] = 9;                               /* bit 0 on, bit 3 interrupt */
}
#endif

#endif /* BENCH_TIMER_H */
