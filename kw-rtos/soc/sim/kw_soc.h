/* SoC of the host simulation. Its only hardware of its own is ONE lock cell, modelled in arch/sim/kw_arch_sim.c; everything
 * else is on the simulated register bus. */
#ifndef KW_SOC_SIM_H
#define KW_SOC_SIM_H

#ifndef __ASSEMBLER__
#include "kw_sim.h"

#define kw_soc_synclock_try(cell, core)     kw_sim_synclock_try(cell, core)
#define kw_soc_synclock_release(cell, core) kw_sim_synclock_release(cell, core)
#endif
#endif /* KW_SOC_SIM_H */
