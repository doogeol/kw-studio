/* kw-rtos: atomic operations made of plain loads and stores. The guard excludes the other cores,
 * the interrupt mask excludes the handlers of this core. */
#include <kw/kw_export.h>
#include "kw_guard.h"

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
#define tas_masked(word) kw_atomic_tas(word)
#else
/* kw_atomic_tas() for a caller that has masked interrupts already: the guard slot belongs to the core. */
static inline __attribute__((always_inline)) uint32_t tas_masked(uint32_t *word)
{
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(word);
    if (!old)
        kw_arch_store(word, 1u);            /* stores ONLY when the word was free */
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
    while (tas_masked(word))                /* one attempt ... */
        while (kw_arch_load(word))          /* ... then wait with plain loads */
            kw_arch_cpu_relax();
}
#endif

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK || KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK     /* UP: in kw/kw_atomic.h */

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

#elif KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && KW_CFG_MODULES     /* only modules call these two */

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

/* ---- exports for loadable modules ------------------------------------------------------------------ */
#if KW_CFG_MODULES && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP     /* the real functions, from the bodies in kw/kw_atomic.h */
KW_EXPORT_THIN(kernel, kw_atomic_load);
KW_EXPORT_THIN(kernel, kw_atomic_rmw);
KW_EXPORT_THIN(kernel, kw_atomic_cas_val);
#elif KW_CFG_MODULES
KW_EXPORT(kernel, kw_atomic_rmw);
KW_EXPORT(kernel, kw_atomic_cas_val);
#endif
