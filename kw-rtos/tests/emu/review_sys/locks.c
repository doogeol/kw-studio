/* Software mutual exclusion on NCORES cores that run the same code (built for Cortex-M0, see test_locks.py).
 *
 * The host starts every core at one of the worker functions with its number in r0 and a stack of its own; there
 * is no start code, so nothing here may need .data.  A worker takes the lock 'rounds' times, increments the shared
 * counter with a plain load / add / store, and then sleeps for good. */
#include <stdint.h>

#ifndef NCORES
#define NCORES 3
#endif
#define NOINLINE __attribute__((noinline))

volatile uint32_t flag[NCORES];         /* 1: this core wants, or has, the lock */
volatile uint32_t counter, owner, violations, rounds, finished[NCORES];

static inline void barrier(void)
{
    __asm__ volatile ("dmb" ::: "memory");
}

/* Set my flag, look at all the others, take the flag back if any of them is set, try again. */
NOINLINE void lock_naive(uint32_t me)
{
    for (;;) {
        uint32_t others = 0;
        flag[me] = 1;
        barrier();
        for (uint32_t i = 0; i < NCORES; i++)
            if (i != me)
                others |= flag[i];
        if (!others)
            return;
        flag[me] = 0;
        barrier();
    }
}

/* The same without a branch that depends on the core number: every core has exactly the same path through it. */
NOINLINE void lock_sum(uint32_t me)
{
    for (;;) {
        uint32_t set = 0;
        flag[me] = 1;
        barrier();
        for (uint32_t i = 0; i < NCORES; i++)
            set += flag[i];
        if (set == 1)                   /* only mine */
            return;
        flag[me] = 0;
        barrier();
    }
}

/* Retreat as soon as one other flag is seen: the path length depends on the core number even more. */
NOINLINE void lock_early(uint32_t me)
{
    uint32_t i;
    do {
        flag[me] = 0;
        barrier();
        flag[me] = 1;
        barrier();
        for (i = 0; i < NCORES; i++)
            if (i != me && flag[i])
                break;
    } while (i < NCORES);
}

/* Burns and Lynch: retreat only for cores with a lower number, wait for those with a higher one. */
NOINLINE void lock_burns_lynch(uint32_t me)
{
    uint32_t i;
retry:
    flag[me] = 0;
    barrier();
    for (i = 0; i < me; i++)
        if (flag[i])
            goto retry;
    flag[me] = 1;
    barrier();
    for (i = 0; i < me; i++)
        if (flag[i])
            goto retry;
    for (i = me + 1; i < NCORES; i++)
        while (flag[i])
            ;
}

/* A hardware semaphore: reading 0 takes it, writing 0 gives it back.  The software flag is only decoration here. */
NOINLINE void lock_semaphore(uint32_t me)
{
    while (*(volatile uint32_t *)0x40002000)
        ;
    flag[me] = 1;
}

NOINLINE void lock_none(uint32_t me)
{
    (void)me;
}

NOINLINE void unlock(uint32_t me)
{
    barrier();
    flag[me] = 0;
    *(volatile uint32_t *)0x40002000 = 0;       /* nothing listens there, except in the semaphore test */
}

NOINLINE void critical_section(uint32_t me)
{
    owner = me;
    counter++;
    if (owner != me)
        violations++;
}

#define WORKER(name)                                                    \
    __attribute__((noreturn)) void worker_##name(uint32_t me)           \
    {                                                                   \
        for (uint32_t n = rounds; n; n--) {                             \
            lock_##name(me);                                            \
            critical_section(me);                                       \
            unlock(me);                                                 \
        }                                                               \
        finished[me] = 1;                                               \
        for (;;)                                                        \
            __asm__ volatile ("wfi");                                   \
    }

WORKER(naive)
WORKER(sum)
WORKER(early)
WORKER(burns_lynch)
WORKER(semaphore)
WORKER(none)
