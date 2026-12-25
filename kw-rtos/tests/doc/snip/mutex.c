/* doc/kernel/mutex.md: mutual exclusion, priority inheritance, waiting for a condition. */
#include "doc_snip.h"

/* doc:begin basic */
static kw_mutex_t bus_lock;
static uint32_t transfers;

static int transfer(void)
{
    int r = kw_mutex_lock(&bus_lock, KW_MS(100));   /* waits at most 100 ms */

    if (r != KW_OK)
        return r;                                   /* KW_ETIMEOUT: the lock is NOT ours */
    transfers++;                                    /* only the owner is here */
    return kw_mutex_unlock(&bus_lock);
}
/* doc:end basic */

static kw_thread_t low, high;
static uint32_t stacks[2][192] __attribute__((aligned(8)));
static kw_sem_t owned, go;

/* doc:begin inherit */
static void low_main(void *arg)                     /* priority 5: owns the lock for a while */
{
    (void)arg;
    (void)kw_mutex_lock(&bus_lock, KW_FOREVER);
    (void)kw_sem_give(&owned);
    (void)kw_sem_take(&go, KW_FOREVER);
    (void)kw_mutex_unlock(&bus_lock);               /* goes straight to the most urgent waiter */
}

static void high_main(void *arg)                    /* priority 1 */
{
    (void)arg;
    (void)transfer();
}

static void inherit(void)
{
    kw_thread_info_t info;

    (void)kw_thread_create(&low, "low", low_main, NULL, stacks[0], sizeof stacks[0], 5, KW_AFFINITY_ANY);
    (void)kw_sem_take(&owned, KW_FOREVER);
    (void)kw_thread_create(&high, "high", high_main, NULL, stacks[1], sizeof stacks[1], 1, KW_AFFINITY_ANY);
    while (kw_thread_state(&high) != KW_THREAD_BLOCKED)
        (void)kw_thread_sleep(1);
    (void)kw_thread_get_info(&low, &info);
    doc_print("low has priority %u and runs with %u\n", info.base_prio, info.prio);
    (void)kw_sem_give(&go);
    (void)kw_thread_join(&high, KW_FOREVER);
    (void)kw_thread_join(&low, KW_FOREVER);
}
/* doc:end inherit */

/* doc:begin cond */
static kw_cond_t changed;
static uint32_t level;                              /* protected by bus_lock */

static void wait_for_level(uint32_t want)
{
    (void)kw_mutex_lock(&bus_lock, KW_FOREVER);
    while (level < want)                            /* always a loop: another thread may have been faster */
        (void)kw_cond_wait(&changed, &bus_lock, KW_FOREVER);    /* gives the lock up while it sleeps */
    doc_print("level %u\n", level);
    (void)kw_mutex_unlock(&bus_lock);
}

static void raise_level(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        (void)kw_mutex_lock(&bus_lock, KW_FOREVER);
        level++;
        (void)kw_mutex_unlock(&bus_lock);
        (void)kw_cond_signal(&changed);
    }
}
/* doc:end cond */

void doc_main(void)
{
    kw_mutex_init(&bus_lock);
    kw_cond_init(&changed);
    kw_sem_init(&owned, 0, 1);
    kw_sem_init(&go, 0, 1);
    doc_print("transfer: %d\n", transfer());
    inherit();
    (void)kw_thread_create(&low, "raise", raise_level, NULL, stacks[0], sizeof stacks[0], 5, KW_AFFINITY_ANY);
    wait_for_level(3);
    (void)kw_thread_join(&low, KW_FOREVER);
}
