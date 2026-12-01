/* kw-rtos atomic operations (safe across cores and in ISRs).
 * On Cortex-M3 these compile to LDREX/STREX loops. */
#ifndef KW_ATOMIC_H
#define KW_ATOMIC_H

#include <stdint.h>

typedef uint32_t kw_atomic_t;

static inline uint32_t kw_atomic_get(const kw_atomic_t *a)
{
    return __atomic_load_n(a, __ATOMIC_SEQ_CST);
}
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v)
{
    __atomic_store_n(a, v, __ATOMIC_SEQ_CST);
}
/* add/sub/or/and/xor return the PREVIOUS value. */
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v)
{
    return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST);
}
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v)
{
    return __atomic_fetch_sub(a, v, __ATOMIC_SEQ_CST);
}
static inline uint32_t kw_atomic_inc(kw_atomic_t *a) { return kw_atomic_add(a, 1); }
static inline uint32_t kw_atomic_dec(kw_atomic_t *a) { return kw_atomic_sub(a, 1); }
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v)
{
    return __atomic_fetch_or(a, v, __ATOMIC_SEQ_CST);
}
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v)
{
    return __atomic_fetch_and(a, v, __ATOMIC_SEQ_CST);
}
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v)
{
    return __atomic_fetch_xor(a, v, __ATOMIC_SEQ_CST);
}
/* Set to `new_v` only if it equals `old_v`. Returns 1 on success. */
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return __atomic_compare_exchange_n(a, &old_v, new_v, 0, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
}

/* Bit arrays: `a` points to enough kw_atomic_t words for the bit index. */
static inline int kw_atomic_test_bit(const kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_get(&a[bit / 32]) >> (bit % 32)) & 1u;
}
static inline void kw_atomic_set_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_or(&a[bit / 32], 1u << (bit % 32));
}
static inline void kw_atomic_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32)));
}
/* Returns the previous value of the bit. */
static inline int kw_atomic_test_and_set_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_or(&a[bit / 32], 1u << (bit % 32)) >> (bit % 32)) & 1u;
}
static inline int kw_atomic_test_and_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32))) >> (bit % 32)) & 1u;
}

#endif /* KW_ATOMIC_H */
