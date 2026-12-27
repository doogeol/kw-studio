/* Thread pool of the host tests, see kw_test_pool.h.
 * 호스트 테스트용 스레드 풀이다. kw_test_pool.h를 본다. */
#include "kw_test_pool.h"

kw_thread_t threads[MAX_THREADS];
uint32_t stacks[MAX_THREADS][STACK_WORDS];
uint32_t nthreads;
kw_sem_t done;

void kw_test_area_init(void) { kw_sem_init(&done, 0, 0); }

kw_thread_t *spawn(const char *name, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity)
{
    kw_thread_t *t;
    if (nthreads >= MAX_THREADS) {
        printf("out of test threads\n");
        exit(2);
    }
    t = &threads[nthreads];
    if (kw_thread_create(t, name, fn, arg, stacks[nthreads], sizeof(stacks[0]), prio, affinity) != KW_OK) {
        printf("thread create failed\n");
        exit(2);
    }
    nthreads++;
    return t;
}

void wait_done(int n)
{
    while (n--)
        CHECK(kw_sem_take(&done, 20000) == KW_OK);
}
