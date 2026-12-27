/* SoC of the host simulation. Its only hardware of its own is ONE lock cell, modelled in arch/sim/kw_arch_sim.c; everything
 * else is on the simulated register bus.
 * 호스트 시뮬레이션용 SoC다. 자체 하드웨어는 arch/sim/kw_arch_sim.c에서 모델링한 잠금 셀 하나뿐이다. 나머지는 모두
 * 시뮬레이션한 레지스터 버스에 있다. */
#ifndef KW_SOC_SIM_H
#define KW_SOC_SIM_H

#ifndef __ASSEMBLER__
#include "kw_sim.h"

#define kw_soc_synclock_try(cell, core)     kw_sim_synclock_try(cell, core)
#define kw_soc_synclock_release(cell, core) kw_sim_synclock_release(cell, core)
#endif

/* Test sets with this definition take the time of the kernel from the timer device of /chosen/kw,system-timer, as a chip with
 * such a device does (kw/systimer.h). The others have the clock of arch/sim/kw_arch_sim.c. KW_SIM_CLOCK_START: a function of
 * the test that counts the starts and calls kw_systimer_start().
 * 이 정의가 있는 테스트 구성은 해당 장치를 갖춘 칩처럼 /chosen/kw,system-timer가 지정한 타이머 장치에서 커널 시간을
 * 얻는다(kw/systimer.h). 나머지는 arch/sim/kw_arch_sim.c의 시계를 쓴다. KW_SIM_CLOCK_START는 시작 횟수를 세고
 * kw_systimer_start()를 호출하는 테스트 함수다. */
#if defined(KW_SIM_CLOCK_FROM_SOC) || KW_CFG_TICK_FROM_SYSTIMER
#ifndef __ASSEMBLER__
#include <kw/systimer.h>
#ifdef KW_SIM_CLOCK_START
void KW_SIM_CLOCK_START(void);
#define kw_soc_clock_start()        KW_SIM_CLOCK_START()
#else
#define kw_soc_clock_start()        kw_systimer_start()
#endif
#define kw_soc_clock_ticks()        kw_systimer_ticks()
#define kw_soc_alarm_set(tick)      kw_systimer_alarm_set(tick)
#endif
#define KW_SOC_HAS_SHARED_COUNTER   1
#endif
#endif /* KW_SOC_SIM_H / KW_SOC_SIM_H 헤더 가드 */
