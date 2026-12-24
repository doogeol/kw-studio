/* kw-rtos: atomic operations made of plain loads and stores. The guard excludes the other cores,
 * the interrupt mask excludes the handlers of this core. */
#include "kw_guard.h"

#if KW_CFG_NUM_CORES > 1
void kw_spin_acquire(uint32_t *word)
{
    while (kw_atomic_tas(word))             /* one attempt ... */
        while (kw_arch_load(word))          /* ... then wait with plain loads */
            kw_arch_cpu_relax();
}
#endif

#if KW_CFG_ATOMIC_BACKEND != KW_ATOMIC_NATIVE

uint32_t kw_atomic_tas(uint32_t *word)
{
    kw_key_t key = kw_arch_irq_save();      /* first: the guard slot belongs to the core */
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(word);
    if (!old)
        kw_arch_store(word, 1u);            /* stores ONLY when the word was free */
    kw_guard_unlock(me);
    kw_arch_irq_restore(key);
    return old;
}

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

#elif KW_CFG_MODULES                        /* NATIVE: only modules call these two */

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

#if KW_CFG_MODULES
uint32_t kw_atomic_load(const kw_atomic_t *a) { return kw_atomic_get(a); }
#endif

/* ---- exports for loadable modules ------------------------------------------------------------------ */
#include "kw/kw_export.h"
#if KW_CFG_MODULES
KW_EXPORT(kernel, kw_atomic_load);
KW_EXPORT(kernel, kw_atomic_rmw);
KW_EXPORT(kernel, kw_atomic_cas_val);
#endif
