/* kw-rtos: the guard as a software lock made of plain loads, stores and a barrier.
 *
 * The protocol: (1) set my flag, (2) look whether another core has its flag up, (3) alone: acquired,
 * (4) not alone, two or more cores have taken the lock at the same time: give my flag up, take it
 * again, look again. A core enters only after a look that has shown it alone.
 * KW_SWLOCK_LITERAL is exactly that. Cores that run in step may then give up and try again together
 * for ever, so the other variants change one rule: a core gives up only for a LOWER-numbered core and
 * then waits until that flag is down; the lowest contender keeps its flag and looks again.
 * KW_SWLOCK_TURN adds a turn word around it: every core gets in after a bounded number of others.
 *
 * tests/emu/kwlockmc.py checks every variant as a model: whoever changes an access here changes the
 * model, too. The words are 0 at start and never written again by start code. */
#include "kw_guard.h"

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
#pragma message "KW_SWLOCK_LITERAL livelocks when cores run in step"    /* #warning would stop under -Werror */
#endif

#if KW_CFG_SWLOCK_WORD_FLAGS
/* One word per core, written only by that core. */
static KW_ARCH_SHARED_DATA volatile uint32_t swl_flag[KW_CFG_NUM_CORES];
#define SWL_MINE(me) swl_flag[me]

static void flags_lock(uint32_t me)
{
    uint32_t j;
retry:
    swl_flag[me] = 1u;                              /* (1) */
    kw_smp_mb();                                    /* (a) my flag is visible before I look */
    for (j = 0; j < me; j++)                        /* (2) */
        if (swl_flag[j]) {                          /* a lower-numbered core contends */
            swl_flag[me] = 0u;                      /* (4) give up myself */
            while (swl_flag[j])                     /* wait for it: without this wait the lock can livelock */
                kw_arch_cpu_relax();
            goto retry;                             /* take again, re-check everything */
        }
    for (j = me + 1u; j < KW_CFG_NUM_CORES; j++)
        while (swl_flag[j])                         /* a higher-numbered core gives up */
            kw_arch_cpu_relax();
}                                                   /* (3) alone */

#else
/* One byte per core in one word: one load sees every flag. Little endian, at most 4 cores. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "KW_CFG_SWLOCK_WORD_FLAGS=0 is written for a little-endian CPU"
#endif
static KW_ARCH_SHARED_DATA volatile union { uint32_t all; uint8_t of[4]; } swl_flag;
#define SWL_MINE(me) swl_flag.of[me]

static void flags_lock(uint32_t me)
{
    uint32_t others = ~(0xFFu << (8u * me));
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
    for (;;) {
        swl_flag.of[me] = 1u;
        kw_smp_mb();
        if (!(swl_flag.all & others))
            return;
        swl_flag.of[me] = 0u;                       /* not alone: everyone gives up */
    }
#else
    uint32_t lower = (1u << (8u * me)) - 1u, s;
    for (;;) {
        swl_flag.of[me] = 1u;
        kw_smp_mb();
        while (!((s = swl_flag.all) & lower)) {
            if (!(s & others))
                return;
            kw_arch_cpu_relax();
        }
        swl_flag.of[me] = 0u;
        while (swl_flag.all & lower)
            kw_arch_cpu_relax();
    }
#endif
}
#endif

#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
#if KW_CFG_SWLOCK_WORD_FLAGS
static KW_ARCH_SHARED_DATA volatile uint32_t swl_want[KW_CFG_NUM_CORES];
#else
static KW_ARCH_SHARED_DATA volatile uint8_t swl_want[KW_CFG_NUM_CORES];
#endif
static KW_ARCH_SHARED_DATA volatile uint32_t swl_turn;      /* written only inside the lock */
#endif

void kw_guard_lock(uint32_t me)
{
#if KW_CFG_LOCK_DEBUG
    if (SWL_MINE(me))
        kw_fatal_hook(2, 0);                       /* recursion, or interrupts were not masked */
#endif
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
    swl_want[me] = 1u;
    kw_smp_mb();
    for (;;) {                                      /* let the core go first whose turn it is */
        uint32_t t = swl_turn;
        if (t == me || !swl_want[t])
            break;
        kw_arch_cpu_relax();
    }
#endif
    flags_lock(me);
    kw_smp_mb();                                    /* (b) the look before the protected accesses */
}

void kw_guard_unlock(uint32_t me)
{
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
    uint32_t t;

    kw_smp_mb();
    swl_want[me] = 0u;
    kw_smp_mb();
    t = swl_turn;
    if (!swl_want[t])                               /* that core does not want, or it was me */
        swl_turn = t + 1u == KW_CFG_NUM_CORES ? 0u : t + 1u;
#endif
    kw_smp_mb();                                    /* (c) the protected store before the release */
    SWL_MINE(me) = 0u;
}
#endif
