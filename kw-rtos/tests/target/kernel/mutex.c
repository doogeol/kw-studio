/* Three threads of different priority with one mutex and every kind of call: without limit, with a limit that runs out, as
 * an attempt, with interrupts masked, twice, and an unlock by somebody else. tests/emu/kernel/run_mutex.py looks at the
 * mutex and the threads whenever no core has interrupts masked. */
#include "test_image.h"

#define WORKERS 3u
#define ROUNDS  400u

static kw_mutex_t mutex;
static kw_thread_t threads[WORKERS];
static uint32_t stacks[WORKERS][192];
static uint32_t inside, running = WORKERS;
static kw_mutex_t done_lock;

/* The runner reads these: where things are, and how often each end of a call was seen. */
KW_USED const uint32_t *volatile places;
KW_USED volatile uint32_t bad, taken, refused, timed_out, masked_out;
static uint32_t table[9 + WORKERS];

FATAL_ENDS_THE_RUN

static void add(volatile uint32_t *what) { (void)kw_atomic_inc((kw_atomic_t *)(uintptr_t)what); }

static void worker(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, seed = 77u + me, i;

    for (i = 0; i < ROUNDS; i++) {
        uint32_t kind, key;
        int r;

        seed = seed * 1103515245u + 12345u;
        kind = (seed >> 16) % 8u;
        if (kind == 0u) {
            key = kw_irq_lock();
            r = kw_mutex_lock(&mutex, KW_FOREVER);
            kw_irq_unlock(key);
        } else {
            r = kw_mutex_lock(&mutex, kind == 1u ? KW_NO_WAIT : kind == 2u ? 1u : KW_FOREVER);
        }
        if (r == KW_OK) {
            if (inside++ != 0u)
                add(&bad);
            add(&taken);
            if (kind == 3u && (kw_mutex_lock(&mutex, KW_FOREVER) != KW_OK || kw_mutex_unlock(&mutex) != KW_OK))
                add(&bad);
            if (kind == 4u && (seed >> 20) % 8u == 0u)
                kw_thread_sleep(2);                     /* the limit of the others runs out */
            inside--;
            if (kw_mutex_unlock(&mutex) != KW_OK)
                add(&bad);
        } else {
            add(r == KW_EAGAIN ? &refused : r == KW_ETIMEOUT ? &timed_out : r == KW_EISR ? &masked_out : &bad);
            if (kw_mutex_unlock(&mutex) != KW_EPERM)
                add(&bad);
        }
        if (kind == 5u)
            kw_thread_sleep(1);
        else if (kind == 6u)
            kw_thread_yield();
    }
    kw_mutex_lock(&done_lock, KW_FOREVER);
    i = --running;
    kw_mutex_unlock(&done_lock);
    if (i == 0u)
        finish(bad != 0u || mutex.owner != NULL || mutex.nwait != 0u || mutex.linked);
}

int main(void)
{
    uint32_t i, n = 0;

    kw_kernel_init();
    kw_mutex_init(&mutex);
    kw_mutex_init(&done_lock);
    table[n++] = (uint32_t)(uintptr_t)&mutex.waitq;
    table[n++] = (uint32_t)(uintptr_t)&mutex.owner;
    table[n++] = (uint32_t)(uintptr_t)&mutex.nwait;
    table[n++] = (uint32_t)(uintptr_t)&mutex.linked;
    table[n++] = offsetof(kw_thread_t, node);
    table[n++] = offsetof(kw_thread_t, prio);
    table[n++] = offsetof(kw_thread_t, base_prio);
    table[n++] = offsetof(kw_thread_t, mutexes);
    table[n++] = offsetof(kw_thread_t, state);
    for (i = 0; i < WORKERS; i++) {
        table[n++] = (uint32_t)(uintptr_t)&threads[i];
        (void)kw_thread_create(&threads[i], "worker", worker, (void *)(uintptr_t)i, stacks[i], sizeof(stacks[i]), (uint8_t)(2u + 2u * i),
                               KW_AFFINITY_ANY);
    }
    places = table;
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
