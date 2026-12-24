/* kw-rtos tests: no wake-up of a thread that waits for memory is lost. The dangerous moments are a few instructions long: a
 * thread has found no memory, but nobody can see yet that it waits. This program has a copy of kernel/kw_heap.c of its own that
 * stops there, and in that moment another core brings the memory, in each of the ways there are. The thread must get it: no
 * other event follows. */
#include <time.h>
#include "kw_test_pool.h"
#include "kw_internal.h"

static void moment(int which);
static inline void counted(uint32_t *nwait)
{
    moment(1);
    kw_nwait_inc(nwait);
}
static inline void queued(kw_list_t *q, int timed, kw_tick_t deadline)
{
    moment(2);
    kw_wait_prepare_abs(q, timed, deadline);
}
/* The names of the copy: the program has the heap of the kernel, too. */
#define kw_heap_overhead      copy_overhead
#define kw_heap_init          copy_init
#define kw_heap_add           copy_add
#define kw_heap_alloc         copy_alloc
#define kw_heap_free          copy_free
#define kw_heap_alloc_aligned copy_alloc_aligned
#define kw_heap_resize        copy_resize
#define kw_heap_realloc       copy_realloc
#define kw_heap_info(...)     copy_info(__VA_ARGS__)            /* a structure has this name, too */
#define kw_nwait_inc(nwait)                       counted(nwait)
#define kw_wait_prepare_abs(q, timed, deadline)   queued(q, timed, deadline)
int kw_heap_add(kw_heap_t *h, void *mem, uint32_t size);
int kw_heap_resize(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old);
#include "../../kernel/kw_heap.c"

enum { BY_FREE, BY_RESIZE, BY_ADD, WAYS };
static uint8_t ram[2000 + KW_HEAP_OVERHEAD] __attribute__((aligned(8))), more[1200] __attribute__((aligned(8)));
static kw_heap_t heap;
static void *big, *got;
static int stop_at, ready, go, way;     /* atomic */

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)

/* The waiting thread, with the kernel lock: let the other core bring the memory now. Its call has done that when the bytes
 * are there; then it looks for waiting threads, for which it gets some time. */
static void moment(int which)
{
    const struct timespec some = { 0, 2000000 };
    uint32_t before = GET(heap.free_bytes);

    if (GET(stop_at) != which)
        return;
    PUT(stop_at, 0);
    PUT(go, 1);
    while (GET(heap.free_bytes) == before) { }
    (void)nanosleep(&some, NULL);
}

static void bringer(void *arg)
{
    (void)arg;
    PUT(ready, 1);
    while (!GET(go)) { }
    switch (way) {
    case BY_FREE:   kw_heap_free(&heap, big); break;
    case BY_RESIZE: CHECK(kw_heap_resize(&heap, big, 100, &(uint32_t){ 0 }) == KW_OK); break;
    default:        CHECK(kw_heap_add(&heap, more, sizeof(more)) == KW_OK); break;
    }
    kw_sem_give(&done);
}

static void waiter(void *arg)
{
    (void)arg;
    got = kw_heap_alloc(&heap, 1000, KW_FOREVER);
    kw_sem_give(&done);
}

static void test_moments(void)
{
    int which;

    for (which = 1; which <= 2; which++)
        for (way = 0; way < WAYS; way++) {
            CHECK(kw_heap_init(&heap, ram, sizeof(ram)) == KW_OK);
            big = kw_heap_alloc(&heap, 1900, KW_NO_WAIT);
            CHECK(big != NULL);
            got = NULL;
            PUT(go, 0);
            PUT(ready, 0);
            PUT(stop_at, which);
            spawn("bringer", bringer, NULL, 12, 2);
            while (!GET(ready))                 /* it can only start while nobody has the kernel lock */
                kw_thread_sleep(1);
            spawn("waiter", waiter, NULL, 12, 1);
            wait_done(2);
            if (!got)
                printf("  moment %d, way %d\n", which, way);
            CHECK(got != NULL && GET(stop_at) == 0 && heap.nwait == 0u);
            if (!got)
                return;
        }
}

KW_TESTS_BEGIN
    KW_TEST(test_moments)
KW_TESTS_END
