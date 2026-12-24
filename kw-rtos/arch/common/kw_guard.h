/* kw-rtos: the guard of the emulated atomic operations. Private to arch/common.
 * Interrupts masked; `me` = kw_arch_core_id(). A leaf lock: straight-line code of a few
 * instructions between lock and unlock, no call, no other lock. Not recursive. */
#ifndef KW_GUARD_H
#define KW_GUARD_H

#include <kw/kw_atomic.h>

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK || KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
/* Takes the guard, spinning, and gives it back; both are full barriers towards the protected accesses.
 * kw_swlock.c or kw_synclock.c. */
void kw_guard_lock(uint32_t me);
void kw_guard_unlock(uint32_t me);
#define KW_GUARD_ME() kw_arch_core_id()
#else                                   /* one core: the interrupt mask is the guard */
#define kw_guard_lock(me)   ((void)(me))
#define kw_guard_unlock(me) ((void)(me))
#define KW_GUARD_ME() 0u
#endif

#endif /* KW_GUARD_H */
