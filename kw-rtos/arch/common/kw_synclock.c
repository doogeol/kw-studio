/* kw-rtos: the guard as ONE cell of the hardware lock IP. The register access is the SoC's, two hooks of kw_soc.h
 * that are called with interrupts masked:
 *   int  kw_soc_synclock_try(uint32_t cell, uint32_t core)      one bounded attempt; non-zero only if THIS call made
 *                                                               `core` the owner. Of simultaneous attempts of several
 *                                                               cores exactly one succeeds.
 *   void kw_soc_synclock_release(uint32_t cell, uint32_t core)  gives the cell back; by the owner only
 * kw-rtos에서 하드웨어 잠금 IP의 셀 하나로 가드를 구현한다. SoC가 레지스터에 접근한다. 인터럽트를 마스킹한 상태에서 kw_soc.h의
 * 두 훅을 호출한다. int kw_soc_synclock_try(uint32_t cell, uint32_t core)는 한 번만 제한된 시간 동안 시도한다. 이번 호출로
 * `core`가 소유자가 됐을 때만 0이 아닌 값을 반환한다. 여러 코어가 동시에 시도하면 정확히 하나만 성공한다. void
 * kw_soc_synclock_release(uint32_t cell, uint32_t core)는 셀을 돌려준다. 소유자만 호출한다. */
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
    kw_smp_mb();                                    /* the claim before the protected load
                                                     * 보호 대상에서 읽기 전에 소유권을 얻는다. */
}

void kw_guard_unlock(uint32_t me)
{
    kw_smp_mb();                                    /* the protected store before the release / 해제하기 전에 보호 대상에 쓴다. */
    kw_soc_synclock_release(GUARD_CELL, me);
}
#endif
