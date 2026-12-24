/* kw-rtos atomic operations on 32-bit words, between threads, interrupt handlers and cores.
 *
 * Every public kw_atomic_ function may be called in every context that the kernel mask covers: threads, interrupt
 * handlers, boot, with or without interrupts masked. Not in an NMI or fault handler, nor in a handler more urgent than
 * KW_CFG_KERNEL_IRQ_PRIO. None of them blocks; where the hardware has no exclusive accesses between cores, an
 * operation waits for the operations of the other cores that came first.
 *
 * Every one is sequentially consistent with every other one and is a compiler barrier, also in one-core builds: what
 * a core wrote before an operation is seen by a core that has seen the result of the operation. A word must be
 * initialised before it is shared, and while it is shared only these functions may write it.
 *
 * KW_CFG_ATOMIC_BACKEND chooses how the operations are made. A module file calls three functions of its firmware and
 * runs with every backend.
 *
 * Compiler atomics (__atomic_, __sync_, _Atomic, atomic_flag) are allowed only here and in arch/: on a Cortex-M0 they are
 * calls of functions that do not exist, or silently not atomic. */
#ifndef KW_ATOMIC_H
#define KW_ATOMIC_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/linker.h>                  /* KW_THIN */

/* A word that only the functions below write while it is shared. */
typedef uint32_t kw_atomic_t;

#ifndef kw_barrier                      /* also in kw/kw_arch.h, which a module does not include */
#define kw_barrier() __asm__ volatile("" : : : "memory")
#endif

/* With one core and no exclusive accesses the interrupt mask is the whole guard: built-in code has the three functions
 * below in place. Everywhere else, and for every module, they are ordinary functions. */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP
#define KW_ATOMIC_FN KW_THIN
#else
#define KW_ATOMIC_FN
#endif

/* ---- the three functions that a module file calls -----------------------------------------------
 * A firmware with KW_CFG_MODULES has all three, whatever its backend. Code that is not generic uses the named
 * operations further down. */
/* Returns the value of the word. */
KW_ATOMIC_FN uint32_t kw_atomic_load(const kw_atomic_t *a);
/* Every read-modify-write in one: the new value is ((old & and_mask) ^ xor_mask) + add. Returns the old one. */
KW_ATOMIC_FN uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add);
/* Stores `desired` only if the word equals `expect`. Returns the value found: it was stored if that is `expect`. */
KW_ATOMIC_FN uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired);

#ifndef KW_MODULE_BUILD                 /* a module is built for any number of cores: it uses the functions only */
#include <kw/kw_arch.h>
/* Full barrier between cores: every earlier load and store of this core is ordered before every later one, as the
 * other cores see them. Any context. With one core, or with KW_CFG_SMP_BARRIER=0, only the compiler is held back
 * (the simulation always makes a real barrier): towards devices and bus masters use kw_arch_mb(). */
#if (KW_CFG_NUM_CORES > 1 && KW_CFG_SMP_BARRIER) || defined(KW_ARCH_MB_ALWAYS)
#define kw_smp_mb() kw_arch_mb()
#else
#define kw_smp_mb() kw_barrier()
#endif
#endif

/* ---- load and store ----------------------------------------------------------------------------- */
/* Returns the value of the word. */
#ifdef KW_MODULE_BUILD
static inline uint32_t kw_atomic_get(const kw_atomic_t *a) { return kw_atomic_load(a); }
#else
static inline uint32_t kw_atomic_get(const kw_atomic_t *a)
{
    uint32_t v;
    kw_barrier();
    v = kw_arch_load(a);
    kw_smp_mb();
    return v;
}
#endif

/* Stores `v`. */
#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND <= KW_ATOMIC_UP
/* NATIVE, UP: a plain store cannot fall between the load and the store of another operation. */
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v)
{
    kw_smp_mb();
    kw_arch_store(a, v);
    kw_smp_mb();
}
#else
/* SWLOCK, SYNCLOCK, modules: it could, and would be lost. The store takes the guard as well. */
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v) { (void)kw_atomic_rmw(a, 0u, v, 0u); }
#endif

#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP    /* the bodies for built-in code */
KW_ATOMIC_FN uint32_t kw_atomic_load(const kw_atomic_t *a)      /* kw_atomic_get() is static and may not be used here */
{
    uint32_t v;
    kw_barrier();
    v = kw_arch_load(a);
    kw_smp_mb();
    return v;
}
KW_ATOMIC_FN uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = kw_arch_load(a);

    kw_arch_store(a, ((old & and_mask) ^ xor_mask) + add);
    kw_arch_irq_restore(key);
    return old;
}
KW_ATOMIC_FN uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = kw_arch_load(a);

    if (old == expect)
        kw_arch_store(a, desired);
    kw_arch_irq_restore(key);
    return old;
}
#endif

/* ---- read-modify-write: each returns the PREVIOUS value ------------------------------------------ */
#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
/* Stores `v`. */
static inline uint32_t kw_atomic_xchg(kw_atomic_t *a, uint32_t v) { return __atomic_exchange_n(a, v, __ATOMIC_SEQ_CST); }
/* Adds `v`, modulo 2^32. */
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
/* Subtracts `v`, modulo 2^32. */
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_sub(a, v, __ATOMIC_SEQ_CST); }
/* Sets the bits that are 1 in `v`. */
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_or(a, v, __ATOMIC_SEQ_CST); }
/* Clears the bits that are 0 in `v`. */
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_and(a, v, __ATOMIC_SEQ_CST); }
/* Inverts the bits that are 1 in `v`. */
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_xor(a, v, __ATOMIC_SEQ_CST); }
/* Stores `new_v` only if the word equals `old_v`. Returns 1 if it did, else 0; never fails without a reason. */
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return __atomic_compare_exchange_n(a, &old_v, new_v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
#else
static inline uint32_t kw_atomic_xchg(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, 0u, v, 0u); }
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, 0u, v); }
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, 0u, 0u - v); }
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~v, v, 0u); }
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, v, 0u, 0u); }
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, v, 0u); }
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return kw_atomic_cas_val(a, old_v, new_v) == old_v;
}
#endif
/* Adds 1. */
static inline uint32_t kw_atomic_inc(kw_atomic_t *a) { return kw_atomic_add(a, 1u); }
/* Subtracts 1. */
static inline uint32_t kw_atomic_dec(kw_atomic_t *a) { return kw_atomic_sub(a, 1u); }

/* ---- bit arrays: `a` points to enough words for the bit index `bit`, bit 0 is the lowest of a[0] --- */
/* Returns the bit, 0 or 1. */
static inline int kw_atomic_test_bit(const kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_get(&a[bit / 32]) >> (bit % 32)) & 1u;
}
/* Sets the bit. */
static inline void kw_atomic_set_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_or(&a[bit / 32], 1u << (bit % 32));
}
/* Clears the bit. */
static inline void kw_atomic_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32)));
}
/* Sets the bit. Returns its previous value, 0 or 1. */
static inline int kw_atomic_test_and_set_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_or(&a[bit / 32], 1u << (bit % 32)) >> (bit % 32)) & 1u;
}
/* Clears the bit. Returns its previous value, 0 or 1. */
static inline int kw_atomic_test_and_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32))) >> (bit % 32)) & 1u;
}

#ifndef KW_MODULE_BUILD
/* ---- kernel and architecture only: not for drivers, subsystems or applications ------------------- */

/* A "tas word" is 0 or 1. It is taken with kw_atomic_tas(), given back by its owner with kw_atomic_release(), and
 * touched by nothing else. tas stores 1 only after it has read 0; that is why the release may be a plain store. */
/* Takes the word if it is free. Returns the old value: 0 = taken by this call. A full barrier. */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
static inline uint32_t kw_atomic_tas(uint32_t *word) { return __atomic_exchange_n(word, 1u, __ATOMIC_SEQ_CST); }
#else
uint32_t kw_atomic_tas(uint32_t *word);
#endif
/* Gives a tas word back: everything written before is seen by the next owner. No barrier behind the store. */
static inline void kw_atomic_release(uint32_t *word)
{
    kw_smp_mb();
    kw_arch_store(word, 0u);
}

/* Lock words between cores: tas words again. The caller has interrupts masked from the acquire to the release. One
 * core: the mask is the lock, and the word is not touched. Not recursive, first come is not always first served.
 *   kw_spin_acquire(word)  waits until the word is taken
 *   kw_spin_try(word)      one attempt; returns non-zero if it is taken
 *   kw_spin_release(word)  gives it back */
#if KW_CFG_NUM_CORES > 1
void kw_spin_acquire(uint32_t *word);
#define kw_spin_try(word)     (kw_atomic_tas(word) == 0u)
#define kw_spin_release(word) kw_atomic_release(word)
#else
#define kw_spin_acquire(word) ((void)(word))
#define kw_spin_try(word)     ((void)(word), 1)
#define kw_spin_release(word) ((void)(word))
#endif
#endif /* !KW_MODULE_BUILD */

#endif /* KW_ATOMIC_H */
