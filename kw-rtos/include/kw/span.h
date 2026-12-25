/* kw-rtos: ranges of storage and memory that cannot wrap around, and a limit that is stored twice.
 *
 * Every check of storage code is made of these functions. None of them forms a sum or a product before it is known to fit, so
 * a start or a count from anywhere may be passed. No state, no kernel, any context. */
#ifndef KW_SPAN_H
#define KW_SPAN_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 if [start, start + count) lies in [0, limit). The sum is never formed. count 0 is inside for start <= limit. */
static inline int kw_span_ok(uint32_t start, uint32_t count, uint32_t limit)
{
    return start <= limit && count <= limit - start;
}

/* *out = a * b modulo 2^32. 0: the product does not fit in 32 bits, and *out is not the product. */
static inline int kw_span_mul(uint32_t a, uint32_t b, uint32_t *out)
{
    return !__builtin_mul_overflow(a, b, out);
}

/* *out = a + b modulo 2^32. 0: the sum does not fit in 32 bits, and *out is not the sum. */
static inline int kw_span_add(uint32_t a, uint32_t b, uint32_t *out)
{
    return !__builtin_add_overflow(a, b, out);
}

/* 1 if [a, a + an) and [b, b + bn) share a unit. Both ranges have passed kw_span_ok() against the same limit. */
static inline int kw_span_meets(uint32_t a, uint32_t an, uint32_t b, uint32_t bn)
{
    return an != 0u && bn != 0u && a < b + bn && b < a + an;
}

/* 1 if p is not NULL and the len bytes at p do not reach around the end of the address space. */
static inline int kw_span_mem(const void *p, uint32_t len)
{
    return p != NULL && len <= UINTPTR_MAX - (uintptr_t)p;
}

/* A limit that is written once, when the device is attached, and stored twice: one wild write to RAM cannot move it without
 * being seen. The last check before an address leaves for the device compares with this copy, the check at the entry of a
 * driver with the plain one. With KW_CFG_STORAGE_GUARD=1 it is a second plain copy. */
struct kw_seal {
    uint32_t v;                     /* the limit; valid if kw_seal_ok() */
#if KW_CFG_STORAGE_GUARD > 1
    uint32_t n;                     /* ~v, or the seal is broken */
#endif
};

static inline void kw_seal_set(struct kw_seal *s, uint32_t v)
{
    s->v = v;
#if KW_CFG_STORAGE_GUARD > 1
    s->n = ~v;
#endif
}

/* 1: the limit is the one that was set. An object of zeros is broken: nothing was ever set. */
static inline int kw_seal_ok(const struct kw_seal *s)
{
#if KW_CFG_STORAGE_GUARD > 1
    return (s->v ^ s->n) == 0xFFFFFFFFu;
#else
    (void)s;
    return 1;
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KW_SPAN_H */
