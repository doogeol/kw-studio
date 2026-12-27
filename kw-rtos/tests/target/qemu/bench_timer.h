/* The two timers of the chip that belong to the test programs, whatever kind they are: an interrupt every `cycles` counts of
 * 25 MHz. A request stays until somebody clears it.
 *
 *   BENCH_LINE_*   the timer whose line is the TEST_LINE of the programs
 *   BENCH_LIMIT_*  the one that ends a run
 * 테스트 프로그램이 쓰는 칩의 타이머 두 개는 종류와 관계없이 25 MHz 기준 `cycles` 카운트마다 인터럽트를 발생시킨다. 요청은
 * 지울 때까지 유지된다. BENCH_LINE_*은 프로그램의 TEST_LINE에 연결된 타이머이고 BENCH_LIMIT_*은 실행을 종료하는 타이머다. */
#ifndef BENCH_TIMER_H
#define BENCH_TIMER_H

#include <kw/kw_arch.h>
#include "devicetree_generated.h"

#define BENCH_CLOCK_HZ 25000000u

#ifdef KW_DT_TIM2_REG_BASE
/* STM32F2 (ST RM0033, TIM2 to TIM5), as QEMU has them: they count 1 GHz there, whatever the clock tree says. The line is a pulse
 * at every overflow there, a level on the chip.
 * QEMU의 STM32F2 타이머(ST RM0033, TIM2부터 TIM5까지)는 클록 트리 설정과 관계없이 1 GHz로 카운트한다. QEMU에서는 오버플로마다
 * 인터럽트 라인에 펄스가 발생하고 실제 칩에서는 레벨 신호가 나온다. */
#define BENCH_LINE_BASE  KW_DT_TIM2_REG_BASE
#define BENCH_LINE_IRQ   KW_DT_TIM2_IRQ
#define BENCH_LIMIT_BASE KW_DT_TIM5_REG_BASE    /* 32 bits wide, as TIM2 is / TIM2와 같은 32비트 폭 */
#define BENCH_LIMIT_IRQ  KW_DT_TIM5_IRQ
#define BENCH_LIMIT_PRIO KW_DT_TIM5_IRQ_PRIO
static inline void bench_timer_start(uint32_t base, uint32_t cycles)
{
    volatile uint32_t *tim = (volatile uint32_t *)base;

    tim[0x00 / 4] = 0;                          /* CR1 */
    tim[0x28 / 4] = 1000000000u / BENCH_CLOCK_HZ - 1u;      /* PSC */
    tim[0x2C / 4] = cycles - 1u;                /* ARR */
    tim[0x14 / 4] = 1u;                         /* EGR.UG: takes both, and counts from 0
                                                 * EGR.UG로 두 설정을 모두 적용하고 0부터 카운트한다. */
    tim[0x10 / 4] = 0;                          /* SR */
    tim[0x0C / 4] = 1u;                         /* DIER.UIE */
    tim[0x00 / 4] = 1u;                         /* CR1.CEN */
}
#else
/* The timers of Arm's CMSDK (Arm DDI 0479D, 4.2).
 * Arm의 CMSDK 타이머(Arm DDI 0479D, 4.2절) */
#define BENCH_LINE_BASE  KW_DT_TIMER0_REG_BASE
#define BENCH_LINE_IRQ   KW_DT_TIMER0_IRQ
#define BENCH_LIMIT_BASE KW_DT_TIMER1_REG_BASE
#define BENCH_LIMIT_IRQ  KW_DT_TIMER1_IRQ
#define BENCH_LIMIT_PRIO KW_DT_TIMER1_IRQ_PRIO
static inline void bench_timer_start(uint32_t base, uint32_t cycles)
{
    volatile uint32_t *timer = (volatile uint32_t *)base;   /* CTRL, VALUE, RELOAD, INTCLEAR
                                                             * 레지스터는 CTRL, VALUE, RELOAD, INTCLEAR다 */

    timer[0] = 0;
    timer[3] = 1;
    timer[1] = cycles;
    timer[2] = cycles;
    timer[0] = 9;                               /* bit 0 on, bit 3 interrupt / 비트 0은 켜기, 비트 3은 인터럽트 */
}
#endif

#endif /* BENCH_TIMER_H */
