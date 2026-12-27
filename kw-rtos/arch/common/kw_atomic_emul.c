/* kw-rtos: atomic operations made of plain loads and stores. The guard excludes the other cores,
 * the interrupt mask excludes the handlers of this core.
 * kw-rtos에서 일반 읽기와 쓰기로 원자 연산을 구현한다. 가드로 다른 코어를 막고 인터럽트 마스크로 이 코어의 핸들러를 막는다. */
#include <kw/kw_export.h>
#include "kw_guard.h"

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
#define tas_masked(word) kw_atomic_tas(word)
#else
/* kw_atomic_tas() for a caller that has masked interrupts already: the guard slot belongs to the core.
 * 이미 인터럽트를 마스킹한 호출자용 kw_atomic_tas()다. 가드 slot은 코어별로 할당한다. */
static inline __attribute__((always_inline)) uint32_t tas_masked(uint32_t *word)
{
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(word);
    if (!old)
        kw_arch_store(word, 1u);            /* stores ONLY when the word was free / 워드가 비어 있을 때만 쓴다. */
    kw_guard_unlock(me);
    return old;
}

uint32_t kw_atomic_tas(uint32_t *word)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = tas_masked(word);

    kw_arch_irq_restore(key);
    return old;
}
#endif

#if KW_CFG_NUM_CORES > 1
void kw_spin_acquire(uint32_t *word)
{
    while (tas_masked(word))                /* one attempt ... / 한 번 시도한다. */
        while (kw_arch_load(word))          /* ... then wait with plain loads / 그다음 일반 읽기로 기다린다. */
            kw_arch_cpu_relax();
}
#endif

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK || KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK     /* UP: in kw/kw_atomic.h
     * UP 구현은 kw/kw_atomic.h에 있다. */

uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(a);
    kw_arch_store(a, ((old & and_mask) ^ xor_mask) + add);
    kw_guard_unlock(me);
    kw_arch_irq_restore(key);
    return old;
}

uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(a);
    if (old == expect)
        kw_arch_store(a, desired);
    kw_guard_unlock(me);
    kw_arch_irq_restore(key);
    return old;
}

#elif KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && KW_CFG_MODULES     /* only modules call these two
     * 이 두 함수는 모듈만 호출한다. */

uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    uint32_t old = __atomic_load_n(a, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(a, &old, ((old & and_mask) ^ xor_mask) + add, 1,
                                        __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) { }
    return old;
}

uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    (void)__atomic_compare_exchange_n(a, &expect, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expect;
}
#endif

#if KW_CFG_MODULES && KW_CFG_ATOMIC_BACKEND != KW_ATOMIC_UP
uint32_t kw_atomic_load(const kw_atomic_t *a) { return kw_atomic_get(a); }
KW_EXPORT(kernel, kw_atomic_load);
#endif

/* ---- exports for loadable modules ------------------------------------------------------------------
 * 동적 모듈용 내보내기 항목 */
#if KW_CFG_MODULES && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP     /* the real functions, from the bodies in kw/kw_atomic.h
                                                                 * kw/kw_atomic.h의 본문으로 만든 실제 함수다. */
KW_EXPORT_THIN(kernel, kw_atomic_load);
KW_EXPORT_THIN(kernel, kw_atomic_rmw);
KW_EXPORT_THIN(kernel, kw_atomic_cas_val);
#elif KW_CFG_MODULES
KW_EXPORT(kernel, kw_atomic_rmw);
KW_EXPORT(kernel, kw_atomic_cas_val);
#endif
