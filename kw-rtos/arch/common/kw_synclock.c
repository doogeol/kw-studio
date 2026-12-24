/* kw-rtos: the guard as ONE cell of the hardware lock IP. The register access is the SoC's, two hooks of kw_soc.h
 * that are called with interrupts masked:
 *   int  kw_soc_synclock_try(uint32_t cell, uint32_t core)      one bounded attempt; non-zero only if THIS call made
 *                                                               `core` the owner. Of simultaneous attempts of several
 *                                                               cores exactly one succeeds.
 *   void kw_soc_synclock_release(uint32_t cell, uint32_t core)  gives the cell back; by the owner only */
#include "kw_guard.h"
#include <kw_soc.h>

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
#ifndef kw_soc_synclock_try
#error "KW_ATOMIC_SYNCLOCK: the kw_soc.h of this SoC does not define kw_soc_synclock_try() and kw_soc_synclock_release()"
#endif
#define GUARD_CELL 0u

void kw_guard_lock(uint32_t me)
{
    while (!kw_soc_synclock_try(GUARD_CELL, me))
        kw_arch_cpu_relax();
    kw_smp_mb();                                    /* the claim before the protected load */
}

void kw_guard_unlock(uint32_t me)
{
    kw_smp_mb();                                    /* the protected store before the release */
    kw_soc_synclock_release(GUARD_CELL, me);
}
#endif
