/* The tiny output interface of the differential tests.  The same source is built for Cortex-M0 (run in the
 * simulator) and for the host; everything a test prints goes through out_byte(). */
#ifndef OUT_H
#define OUT_H

#include <stddef.h>
#include <stdint.h>

#ifndef QUICK
#define QUICK 0                         /* 1: smaller workloads (run_all.py --quick) */
#endif
#define NOINLINE __attribute__((noinline))

void out_byte(uint8_t c);               /* the only platform specific primitive */
void out_str(const char *s);
void out_hex(uint32_t v);               /* 8 hex digits */
void out_hex64(uint64_t v);             /* 16 hex digits */
void out_dec(int32_t v);
void out_kv(const char *name, uint32_t v);      /* "name=xxxxxxxx\n" */
void out_kv64(const char *name, uint64_t v);
uint32_t opaque(uint32_t v);            /* returns v, but the compiler cannot know that */
uint64_t opaque64(uint64_t v);
int test_main(void);

static inline uint32_t mix(uint32_t h, uint32_t v)
{
    h = (h ^ v) * 16777619u;
    return (h << 13) | (h >> 19);
}

static inline uint32_t mix64(uint32_t h, uint64_t v)
{
    return mix(mix(h, (uint32_t)v), (uint32_t)(v >> 32));
}

static inline uint32_t rnd(uint32_t *state)     /* xorshift32 */
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

#endif
