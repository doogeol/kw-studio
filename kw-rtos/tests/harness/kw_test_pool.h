/* Thread pool and completion semaphore shared by the tests of one executable. A header of its own, because
 * tests/kernel/test_sched.c has a static object called done. Link kw_test_pool.c when you include it. */
#ifndef KW_TEST_POOL_H
#define KW_TEST_POOL_H

#include "kw_test.h"

#define STACK_WORDS 256
#define MAX_THREADS 200

/* Pool entries are never used again: nthreads only grows. */
extern kw_thread_t threads[MAX_THREADS];
extern uint32_t stacks[MAX_THREADS][STACK_WORDS];
extern uint32_t nthreads;
extern kw_sem_t done;                            /* starts at 0, given once by every thread that is waited for */

/* Creates the next pool thread. Prints a message and ends the program with status 2 when the pool is used up
 * or the creation fails. name, fn, arg, prio, affinity: as for kw_thread_create(). Returns the thread.
 * Runner thread. */
kw_thread_t *spawn(const char *name, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity);

/* n times CHECK(kw_sem_take(&done, 20000) == KW_OK). Runner thread. */
void wait_done(int n);

#endif /* KW_TEST_POOL_H */
