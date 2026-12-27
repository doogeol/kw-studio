/* kw-rtos: the guard of the emulated atomic operations. Private to arch/common.
 * Interrupts masked; `me` = kw_arch_core_id(). A leaf lock: straight-line code of a few
 * instructions between lock and unlock, no call, no other lock. Not recursive.
 * kw-rtos에서 소프트웨어로 구현한 원자 연산의 가드다. arch/common 내부용이다. 인터럽트는 마스킹한 상태이며 `me` =
 * kw_arch_core_id()다. 가장 안쪽에서 잡는 잠금이다. 잡은 뒤 풀기까지 분기 없는 명령 몇 개만 실행하고 함수 호출이나 다른 잠금은
 * 없다. 재귀적으로 잡을 수 없다. */
#ifndef KW_GUARD_H
#define KW_GUARD_H

#include <kw/kw_atomic.h>

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK || KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
/* Takes the guard, spinning, and gives it back; both are full barriers towards the protected accesses.
 * kw_swlock.c or kw_synclock.c.
 * 반복하며 가드를 얻고 다시 돌려준다. 두 연산 모두 보호 대상 접근에 대해 완전한 배리어다. kw_swlock.c 또는 kw_synclock.c에서
 * 구현한다. */
void kw_guard_lock(uint32_t me);
void kw_guard_unlock(uint32_t me);
#define KW_GUARD_ME() kw_arch_core_id()
#else                                   /* one core: the interrupt mask is the guard
                                         * 단일 코어에서는 인터럽트 마스크가 가드 역할을 한다. */
#define kw_guard_lock(me)   ((void)(me))
#define kw_guard_unlock(me) ((void)(me))
#define KW_GUARD_ME() 0u
#endif

#endif /* KW_GUARD_H / KW_GUARD_H 헤더 가드 끝. */
