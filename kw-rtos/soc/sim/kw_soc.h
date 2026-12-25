/* SoC of the host simulation. Its only hardware of its own is ONE lock cell, modelled in arch/sim/kw_arch_sim.c; everything
 * else is on the simulated register bus. */
#ifndef KW_SOC_SIM_H
#define KW_SOC_SIM_H

#ifndef __ASSEMBLER__
#include "kw_sim.h"

#define kw_soc_synclock_try(cell, core)     kw_sim_synclock_try(cell, core)
#define kw_soc_synclock_release(cell, core) kw_sim_synclock_release(cell, core)
#endif

/* Test sets with this definition take the time of the kernel from the timer device of /chosen/kw,system-timer, as a chip with
 * such a device does (kw/systimer.h). The others have the clock of arch/sim/kw_arch_sim.c. KW_SIM_CLOCK_START: a function of
 * the test that counts the starts and calls kw_systimer_start(). */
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
#endif /* KW_SOC_SIM_H */
