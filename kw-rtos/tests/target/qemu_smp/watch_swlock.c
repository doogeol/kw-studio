/* Compiled only in a temporary copy with the lock to check, including the unmodified control.
 * In a real image guard operations are the primitives for atomics. The observer must not use them.
 * 임시 폴더에서 정상 잠금과 결함을 심은 잠금을 같은 코드로 검사한다.
 * 원자 연산이 이 잠금에 의존하므로 관찰 코드에서 원자 연산을 호출하지 않는다. */
#define kw_guard_lock   tested_lock
#define kw_guard_unlock tested_unlock
#include "kw_swlock.c"
#undef kw_guard_lock
#undef kw_guard_unlock

/* Owner 0 is free. Each CPU alone writes its report (phase in the upper byte, owner in the lower).
 * 0은 소유자가 없는 상태다. 각 코어는 자신의 결과만 쓴다. 상위 바이트는 단계, 하위 바이트는 소유자다. */
static KW_ARCH_SHARED_DATA volatile uint32_t owner;
static KW_ARCH_SHARED_DATA volatile uint32_t observed_owner[KW_CFG_NUM_CORES];

static void collision(uint32_t me, uint32_t phase, uint32_t seen)
{
    observed_owner[me] = (phase << 8) | seen;
    kw_smp_mb();
    kw_fatal_hook((int)(0x60u + phase), 0);
}

void kw_guard_lock(uint32_t me)
{
    tested_lock(me);
    uint32_t seen = owner;
    if (seen != 0u)
        collision(me, 1u, seen);
    owner = me + 1u;
    kw_smp_mb();
}

void kw_guard_unlock(uint32_t me)
{
    kw_smp_mb();
    uint32_t seen = owner;
    if (seen != me + 1u)
        collision(me, 2u, seen);
    owner = 0u;
    tested_unlock(me);
}
