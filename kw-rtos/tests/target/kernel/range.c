/* The clean-up of a module's memory: `mod` stands for the block of a module with a thread that takes and releases a
 * mutex of the firmware all the time, a timer that queues work, and a work queue of its own; a thread of the firmware
 * waits on a semaphore in it. Each round lets them run, purges the block as the loader does, overwrites it and looks
 * whether anybody still uses it. Exit code: 1 when the block does not become quiet, 2 when a part of the module has
 * never run. */
#include <string.h>
#include "test_image.h"
#include "kw/kw_work.h"

#define ROUNDS 24u
#define FREED  0x5A5A5A5Au

KW_USED volatile uint32_t rounds, stopped;              /* rounds done; timers that the purge has stopped */
KW_USED volatile uint32_t left_locked, late, changed;   /* the mutex of a dead thread; code of the block that ran after
                                                         * the purge; words of the freed block that were written */
static volatile uint32_t expired, worked, turns;
static struct {
    kw_thread_t user;
    kw_workq_t wq;
    kw_timer_t timer;
    kw_work_t work;
    kw_sem_t gate;
    uint32_t user_stack[128], wq_stack[128];
} mod;
static kw_mutex_t m;
static kw_thread_t loader, waiter;
static uint32_t loader_stack[160], waiter_stack[128];

FATAL_ENDS_THE_RUN

static void user_main(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_mutex_lock(&m, KW_FOREVER);
        turns++;
        (void)kw_mutex_unlock(&m);
    }
}

static void do_work(kw_work_t *w) { (void)w; worked++; }
static void on_time(void *arg) { (void)arg; expired++; (void)kw_work_submit(&mod.wq, &mod.work); }
static void wait_main(void *arg) { (void)arg; (void)kw_sem_take(&mod.gate, KW_FOREVER); }

static void load(void)
{
    memset(&mod, 0, sizeof(mod));
    kw_sem_init(&mod.gate, 0, 1);
    kw_work_init(&mod.work, do_work);
    kw_timer_init(&mod.timer, on_time, NULL);
    (void)kw_workq_start(&mod.wq, "wq", mod.wq_stack, sizeof(mod.wq_stack), 5, KW_AFFINITY_ANY);
    (void)kw_thread_create(&waiter, "waiter", wait_main, NULL, waiter_stack, sizeof(waiter_stack), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&mod.user, "user", user_main, NULL, mod.user_stack, sizeof(mod.user_stack), 6,
                           KW_AFFINITY_ANY);
    (void)kw_timer_start(&mod.timer, 1, 1);
}

static void loader_main(void *arg)
{
    const uintptr_t lo = (uintptr_t)&mod, hi = lo + sizeof(mod);
    uint32_t i, quiet, passes, seen;

    (void)arg;
    for (; rounds < ROUNDS; rounds++) {
        load();
        (void)kw_thread_sleep(3u + rounds % 3u);
        (void)kw_sem_give(&mod.gate);                   /* what the exit() of a module does */
        for (quiet = passes = 0; quiet < 2u; passes++) {
            uint32_t alive;

            stopped += kw_timer_purge_range(lo, hi);
            alive = kw_work_purge_range(lo, hi) < 0;
            alive += kw_thread_scan_range(lo, hi, 1);
            quiet = alive ? 0 : quiet + 1u;
            if (passes > 500u)
                finish(1);
            (void)kw_thread_sleep(1);
        }
        left_locked += m.owner != NULL;
        memset(&mod, 0x5A, sizeof(mod));
        seen = expired + worked + turns;
        (void)kw_thread_sleep(3);
        late += expired + worked + turns != seen;
        for (i = 0; i < sizeof(mod) / sizeof(uint32_t); i++)
            changed += ((const uint32_t *)(const void *)&mod)[i] != FREED;
        (void)kw_thread_join(&waiter, KW_FOREVER);
    }
    finish(expired && worked && turns ? 0u : 2u);
}

int main(void)
{
    kw_kernel_init();
    kw_mutex_init(&m);
    (void)kw_thread_create(&loader, "loader", loader_main, NULL, loader_stack, sizeof(loader_stack), 3,
                           KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
