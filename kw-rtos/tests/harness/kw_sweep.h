/* Sweeps over storage requests: the numbers at which a range check breaks, and the two rules that every request has to keep.
 *
 * The claim of a sweep is a negative: no request that leaves its device ever arrives there. So it is judged at the far end. The
 * models count what no driver may send (kw_sim_violations), and the test holds a copy of the medium:
 *
 *   refused means untouched   an error of a check: the device has seen no command at all, and the medium is what it was
 *   accepted means exact      KW_OK: the medium has changed only where the request says, and no rule was broken
 *
 * Whether a request has to be refused is computed here with 64-bit numbers, not with kw/span.h, which is under test.
 *
 * A test build may lack a layer (KW_GUARD_MUT of kw/guard.h) and is then run with EXPECT FAIL. A failed check says that the test
 * has noticed; kw_sweep_verdict() ends the program in another way, which no control accepts, if
 *   DEFINES KW_SWEEP_MUTANT=1  one layer is missing, and something forbidden has got through: the others do not hold;
 *   DEFINES KW_SWEEP_MUTANT=2  all layers of a path are missing, and nothing got through: the judges are blind.
 *
 * A firmware image has the numbers only: tests/target/qemu/ranges.c. */
#ifndef KW_SWEEP_H
#define KW_SWEEP_H

#include <stdint.h>
#include <kw/kw_config.h>
#if KW_CFG_SIM_BUS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kw_sim_bus.h"
#define KW_SWEEP_FULL() (printf("kw_sweep: KW_SWEEP_MAX is too small\n"), exit(2))
#else
#define KW_SWEEP_FULL() do { } while (1)    /* the runner ends it */
#endif

#ifndef KW_SWEEP_MUTANT
#define KW_SWEEP_MUTANT 0
#endif

/* ---- the numbers ------------------------------------------------------------------------------------------------------- */
#define KW_SWEEP_MAX 96u
struct kw_sweep_set { uint32_t n, v[KW_SWEEP_MAX]; };

static inline void kw_sweep_add(struct kw_sweep_set *s, uint64_t v)
{
    uint32_t i;

    for (i = 0; i < s->n; i++)
        if (s->v[i] == (uint32_t)v)
            return;
    if (s->n == KW_SWEEP_MAX)
        KW_SWEEP_FULL();
    s->v[s->n++] = (uint32_t)v;
}

/* The set for a limit in pieces of `unit`, modulo 2^32: both ends, the neighbours of the powers of two at which something is
 * cut off, the largest numbers. */
static inline void kw_sweep_edges(struct kw_sweep_set *s, uint32_t limit, uint32_t unit)
{
    static const uint8_t cut[] = { 8, 9, 12, 16, 22, 24, 31 };
    const uint32_t ends[] = { 0, 1, unit - 1u, unit, unit + 1u, limit - unit, limit - 1u, limit, limit + 1u, limit + unit,
                              0x7FFFFFFFu, 0xFFFFFFFEu, 0xFFFFFFFFu };
    uint32_t i;

    s->n = 0;
    for (i = 0; i < sizeof ends / sizeof ends[0]; i++)
        kw_sweep_add(s, ends[i]);
    for (i = 0; i < sizeof cut; i++) {
        kw_sweep_add(s, (1u << cut[i]) - 1u);
        kw_sweep_add(s, 1u << cut[i]);
        kw_sweep_add(s, (1u << cut[i]) + 1u);
    }
}

/* The numbers whose product with m wraps to the start of the device, in 32 bits and in the 24 of a flash address. */
static inline void kw_sweep_wraps(struct kw_sweep_set *s, uint32_t m)
{
    uint32_t i;

    for (i = 0; i < 3u; i++) {
        kw_sweep_add(s, (1ull << 32) / m - 1u + i);
        kw_sweep_add(s, (1u << 24) / m - 1u + i);
    }
}

/* [start, start + count) in [0, limit)? */
static inline int kw_sweep_in(uint64_t start, uint64_t count, uint64_t limit) { return start + count <= limit; }

static inline uint32_t kw_sweep_rnd(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 8 ^ *seed << 13;
}

#if KW_CFG_SIM_BUS
/* ---- the judge --------------------------------------------------------------------------------------------------------- */
/* The medium of the model and the test's copy of it. */
struct kw_sweep_medium {
    const uint8_t *is;                      /* what the device holds */
    uint8_t *should;                        /* what it has to hold: the test applies to it what it asks for */
    uint32_t bytes;
    const uint32_t *commands;               /* a counter of the model that every command moves, NULL: it has none */
    uint32_t seen;                          /* its value behind the last request */
    uint32_t bad;                           /* rules broken so far */
};
extern uint32_t kw_sweep_harm;              /* of the program: a forbidden access that got through */
#define KW_SWEEP_MAIN uint32_t kw_sweep_harm;               /* once in a test, at file scope */

static inline void kw_sweep_begin(struct kw_sweep_medium *m)
{
    memcpy(m->should, m->is, m->bytes);
    m->seen = m->commands != NULL ? *m->commands : 0u;
}

/* 1: the medium is what it has to be and no model has complained. Otherwise something got through; the copy follows the medium,
 * and the count of violations is cleared, so that the sweep goes on. `whole`: compares all of a large medium. */
static inline int kw_sweep_accepted(struct kw_sweep_medium *m, const char *what, uint32_t a, uint32_t b, uint32_t c, int whole)
{
    int same = !whole || memcmp(m->is, m->should, m->bytes) == 0, clean = kw_sim_violations == 0u;

    m->seen = m->commands != NULL ? *m->commands : 0u;
    if (same && clean)
        return 1;
    kw_sweep_harm++;
    if (m->bad++ < 5u)
        printf("  %s 0x%x 0x%x 0x%x got through: %s\n", what, a, b, c, clean ? "the medium has changed" : kw_sim_last_violation());
    memcpy(m->should, m->is, m->bytes);
    kw_sim_violations = 0;
    return 0;
}

/* The same behind a refused request: and the device has seen no command. */
static inline int kw_sweep_refused(struct kw_sweep_medium *m, const char *what, uint32_t a, uint32_t b, uint32_t c, int whole)
{
    int silent = m->commands == NULL || *m->commands == m->seen;

    if (!silent && m->bad < 5u)
        printf("  %s 0x%x 0x%x 0x%x was refused, but the device has seen a command\n", what, a, b, c);
    return kw_sweep_accepted(m, what, a, b, c, whole || !silent) && silent;
}

/* Last call of a test, in front of its summary. */
static inline void kw_sweep_verdict(void)
{
    if (KW_SWEEP_MUTANT == 1 && kw_sweep_harm != 0u) {
        printf("kw_sweep: one layer is missing, and %u forbidden accesses got through\n", kw_sweep_harm);
        fflush(stdout);
        _Exit(3);
    }
    if (KW_SWEEP_MUTANT == 2 && kw_sweep_harm == 0u) {
        printf("kw_sweep: no layer is left, and the models have seen nothing: they are blind\n");
        fflush(stdout);
        _Exit(3);
    }
}

#endif /* KW_CFG_SIM_BUS */

#endif /* KW_SWEEP_H */
