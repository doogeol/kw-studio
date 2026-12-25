/* What the module loader asks of the kernel before it frees the memory of a module: no thread, no timer and no work
 * item of that memory is left, and no thread of somebody else comes back to an object in it.
 *
 *   test_module_range          whole unloads: a thread, a work queue with items, a timer in its callback, users outside
 *   test_range_borders         the object decides, or its stack, handler or callback; the end of a range is outside
 *   test_work_handed           an item whose worker has been woken and has not run yet is taken back, and it never runs
 *   test_mutex_count           a thread counts the mutexes it owns on every path by which it gets or loses one
 *   test_scan_mutex_holder     the scan ends no thread that owns a mutex, contended or not
 *   test_scan_spared           a thread that the scan met with mutexes in its hands ends when it has released them
 *   test_scan_hot_mutex        no thread dies with a mutex that it takes and releases all the time on another core
 *   test_two_callbacks         the purge of timers waits for the longer one of two callbacks, and looks again after it
 *   test_purge_reused_timer    the purge leaves a timer alone that its owner has stopped, and whose memory he uses again
 *   test_purge_reused_work     the same for a work item that comes back with a handler of somebody else
 *   test_timer_status          who waits for a timer gets its count from the one that wakes it
 *   test_scan_woken            a waiter that was woken but has not run yet still counts
 *   test_scan_give_up          the memory goes in the first moment in which nobody counts: a waiter whose time is up is
 *                              done with it by then
 *   test_waiter_count          a waiter that got what it waited for is no longer counted
 *   test_thread_list           the list holds copies: names, and the unused stack found in slices
 *   test_thread_list_ends      threads may end while the list is made
 *
 * A module is a block of memory here, as for the loader. A test that waits for something that must happen gives up
 * after AWAIT_TICKS, so that a kernel with a defect fails and does not only run into the time limit. */
#include <unistd.h>
#include "kw_test.h"
#include "kw_internal.h"
#include <kw/kw_work.h>

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1, __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
/* Looks once per tick and stops at the first look that finds cond: what it finds later may be something else. */
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_--) \
            (void)kw_thread_sleep(1); \
        CHECK(met_); \
        if (!met_) \
            printf("  waited for: %s\n", #cond); \
    } while (0)

static kw_thread_t th[4];
static uint32_t stacks[4][1024];

static void start(int i, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity)
{
    CHECK(kw_thread_create(&th[i], "t", fn, arg, stacks[i], sizeof(stacks[i]), prio, affinity) == KW_OK);
}

static void join(int i)
{
    CHECK(kw_thread_join(&th[i], AWAIT_TICKS) == KW_OK);
}

/* One pass of the loader: the timers first, because they start work, then the work, then the threads. */
static uint32_t pass(uintptr_t lo, uintptr_t hi)
{
    uint32_t alive;

    (void)kw_timer_purge_range(lo, hi);
    alive = kw_work_purge_range(lo, hi) < 0;
    return alive + kw_thread_scan_range(lo, hi, 1);
}

/* Passes, one per tick, until two in a row have found nothing: the memory may be reused. 0 if that never comes. */
static int clean(uintptr_t lo, uintptr_t hi, uint32_t most)
{
    uint32_t quiet = 0;

    while (quiet < 2u && most--) {
        quiet = pass(lo, hi) ? 0u : quiet + 1u;
        (void)kw_thread_sleep(1);
    }
    return quiet == 2u;
}

/* Purges the work until the answer is not "in the hands of a worker". A worker between two items of other owners gives
 * that answer too, for a moment. */
static int purge_work(uintptr_t lo, uintptr_t hi)
{
    uint32_t left = AWAIT_TICKS;
    int r;

    while ((r = kw_work_purge_range(lo, hi)) == -1 && left--)
        (void)kw_thread_sleep(1);
    return r;
}

static void sleeper(void *arg) { (void)arg; (void)kw_thread_sleep(KW_FOREVER); }

/* ---- whole unloads ----------------------------------------------------- */
struct mod {
    kw_thread_t thread;
    uint32_t stack[1024];
    kw_workq_t wq;
    uint32_t wq_stack[1024];
    kw_timer_t timer;
    kw_work_t work[3];
    kw_sem_t own, gate, polled;
};
static struct mod *mod;
static volatile uint32_t cb_in, cb_out, wk_in, wk_go, wk_out, fw_runs;

static void mod_timer_cb(void *arg)
{
    COUNT(cb_in);
    usleep(1000);
    if (arg)                    /* a one-shot timer that starts itself again */
        (void)kw_timer_start((kw_timer_t *)arg, 1, 0);
    COUNT(cb_out);
}

static void mod_work(kw_work_t *w)
{
    (void)w;
    COUNT(wk_in);
    while (!GET(wk_go))
        (void)kw_thread_sleep(1);
    COUNT(wk_out);
}

static void fw_work(kw_work_t *w) { (void)w; COUNT(fw_runs); }
static void mod_main(void *arg) { (void)arg; (void)kw_sem_take(&mod->own, KW_FOREVER); }
static void fw_waiter(void *arg) { *(int *)arg = kw_sem_take(&mod->gate, KW_FOREVER); }

static void fw_poller(void *arg)
{
    kw_poll_event_t e;

    kw_poll_event_init(&e, KW_POLL_SEM, &mod->polled, 0);
    *(int *)arg = kw_poll(&e, 1, KW_FOREVER);
}

static void range_timer(uintptr_t lo, uintptr_t hi, int restarts_itself)
{
    uint32_t n;

    PUT(cb_in, 0);
    PUT(cb_out, 0);
    kw_timer_init(&mod->timer, mod_timer_cb, restarts_itself ? &mod->timer : NULL);
    CHECK(kw_timer_start(&mod->timer, 1, restarts_itself ? 0 : 1) == KW_OK);
    for (n = 0; NCORES > 1 && n < 100000u && !GET(cb_in); n++)
        usleep(20);             /* no sleep of the kernel: the callback holds the time up until it has returned */
    AWAIT(GET(cb_in));
    (void)kw_timer_purge_range(lo, hi);
    n = GET(cb_in);
    CHECK(GET(cb_out) == n);                    /* a callback that was running has been waited for */
    (void)kw_thread_sleep(10);
    CHECK(GET(cb_in) == n && !mod->timer.to.active);
}

static void range_work(uintptr_t lo, uintptr_t hi)
{
    static kw_work_t fw;
    uint32_t i, before = GET(fw_runs);

    PUT(wk_in, 0);
    PUT(wk_out, 0);
    PUT(wk_go, 0);
    kw_work_init(&fw, fw_work);
    for (i = 0; i < 3; i++)
        kw_work_init(&mod->work[i], mod_work);
    /* A queue of the firmware loses the items of the range and nothing else. */
    CHECK(kw_work_submit(&kw_sys_workq, &mod->work[0]) == 1);
    AWAIT(GET(wk_in));
    CHECK(kw_work_submit(&kw_sys_workq, &mod->work[1]) == 1);
    CHECK(kw_work_submit(&kw_sys_workq, &fw) == 1);
    CHECK(kw_work_submit(&kw_sys_workq, &mod->work[2]) == 1);
    CHECK(kw_work_purge_range(lo, hi) == -1);           /* the first handler is still running */
    CHECK(!mod->work[1].pending && !mod->work[2].pending && fw.pending);
    PUT(wk_go, 1);
    CHECK(purge_work(lo, hi) == 0 && GET(wk_in) == 1u && GET(wk_out) == 1u);
    CHECK(kw_workq_flush(&kw_sys_workq, KW_FOREVER) == KW_OK && GET(fw_runs) == before + 1u);
    /* A queue in the range loses all of them. */
    PUT(wk_go, 0);
    CHECK(kw_work_submit(&mod->wq, &mod->work[0]) == 1);
    AWAIT(GET(wk_in) == 2u);
    CHECK(kw_work_submit(&mod->wq, &fw) == 1);
    CHECK(kw_work_purge_range(lo, hi) == -1 && !fw.pending);
    PUT(wk_go, 1);
    CHECK(purge_work(lo, hi) == 0 && GET(wk_out) == 2u && GET(fw_runs) == before + 1u);
}

static void test_module_range(void)
{
    uint32_t round;

    for (round = 0; round < 20 && !kw_test_failures; round++) {
        int taken = 1, polled = 1;
        uintptr_t lo, hi;

        mod = (struct mod *)calloc(1, sizeof(*mod));
        lo = (uintptr_t)mod;
        hi = lo + sizeof(*mod);
        kw_sem_init(&mod->own, 0, 1);
        kw_sem_init(&mod->gate, 0, 1);
        kw_sem_init(&mod->polled, 0, 1);
        CHECK(kw_thread_create(&mod->thread, "mod", mod_main, NULL, mod->stack, sizeof(mod->stack), 9,
                               KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_workq_start(&mod->wq, "modq", mod->wq_stack, sizeof(mod->wq_stack), 9, KW_AFFINITY_ANY) == KW_OK);
        start(0, fw_waiter, &taken, 9, KW_AFFINITY_ANY);
        start(1, fw_poller, &polled, 9, KW_AFFINITY_ANY);
        AWAIT(kw_thread_scan_range(lo, hi, 0) == 4u);   /* two of its own, two that wait on its objects */
        if (NCORES > 1)                                 /* off the tick core, which runs the callback */
            CHECK(kw_thread_set_affinity(NULL, KW_CORE(1)) == KW_OK);
        range_timer(lo, hi, round & 1u);
        CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
        range_work(lo, hi);
        CHECK(kw_thread_scan_range(lo, hi, 0) == 4u);   /* without the flag nobody is ended */
        AWAIT(pass(lo, hi) == 2u);                      /* its own go, the others stay and wait */
        CHECK(!clean(lo, hi, 5));
        CHECK(kw_thread_state(&th[0]) == KW_THREAD_BLOCKED && kw_thread_state(&th[1]) == KW_THREAD_BLOCKED);
        CHECK(kw_sem_give(&mod->gate) == KW_OK);        /* the exit() of the module lets them go */
        CHECK(kw_sem_give(&mod->polled) == KW_OK);
        CHECK(clean(lo, hi, AWAIT_TICKS));
        memset(mod, 0x5A, sizeof(*mod));
        free(mod);
        join(0);
        join(1);
        CHECK(taken == KW_OK && polled == KW_OK);
    }
}

/* ---- what lies in a range ---------------------------------------------- */
static void nop_cb(void *arg) { (void)arg; }
static void joiner(void *arg) { (void)kw_thread_join((kw_thread_t *)arg, KW_FOREVER); }

#define FROM(p)       ((uintptr_t)(p))
#define BEHIND(p, n)  ((uintptr_t)(p) + (n))

static void test_range_borders(void)
{
    static kw_timer_t tm;
    static kw_work_t hold, item;

    /* threads: by control block or stack */
    start(0, sleeper, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(kw_thread_state(&th[0]) == KW_THREAD_SLEEPING);
    CHECK(kw_thread_scan_range(FROM(&th[0]) - 64u, FROM(&th[0]), 1) == 0u);
    CHECK(kw_thread_scan_range(FROM(&th[0]) + 1u, BEHIND(&th[0], sizeof(th[0])), 1) == 0u);
    CHECK(kw_thread_scan_range(FROM(&th[0]), FROM(&th[0]), 1) == 0u);
    CHECK(kw_thread_scan_range(FROM(&th[0]), FROM(&th[0]) + 1u, 0) == 1u);
    CHECK(kw_thread_scan_range(FROM(stacks[0]), FROM(stacks[1]), 0) == 1u);
    CHECK(kw_thread_state(&th[0]) == KW_THREAD_SLEEPING);
    AWAIT(kw_thread_scan_range(FROM(stacks[0]), FROM(stacks[1]), 1) == 0u);
    CHECK(kw_thread_state(&th[0]) == KW_THREAD_DEAD);
    /* never the caller */
    CHECK(kw_thread_scan_range(FROM(kw_thread_self()), FROM(kw_thread_self()) + 1u, 1) == 1u);
    /* a thread that waits for the end of one in the range */
    start(1, sleeper, NULL, 9, KW_AFFINITY_ANY);
    start(0, joiner, &th[1], 9, KW_AFFINITY_ANY);
    AWAIT(kw_thread_scan_range(FROM(&th[1]), BEHIND(&th[1], sizeof(th[1])), 0) == 2u);
    CHECK(clean(FROM(&th[1]), BEHIND(&th[1], sizeof(th[1])), AWAIT_TICKS));
    join(0);
    /* timers: by object or callback */
    kw_timer_init(&tm, nop_cb, NULL);
    CHECK(kw_timer_start(&tm, 1000000, 0) == KW_OK);
    CHECK(kw_timer_purge_range(FROM(&tm) - 64u, FROM(&tm)) == 0u);
    CHECK(kw_timer_purge_range(FROM(&tm) + 1u, FROM(&tm) + 2u) == 0u && tm.to.active);
    CHECK(kw_timer_purge_range(FROM(&tm), FROM(&tm) + 1u) == 1u && !tm.to.active);
    CHECK(kw_timer_start(&tm, 1000000, 0) == KW_OK);
    CHECK(kw_timer_purge_range((uintptr_t)nop_cb, (uintptr_t)nop_cb + 1u) == 1u && !tm.to.active);
    /* work: by item or handler; the handler that runs belongs to nobody in the range */
    PUT(wk_in, 0);
    PUT(wk_go, 0);
    kw_work_init(&hold, mod_work);
    kw_work_init(&item, fw_work);
    CHECK(kw_work_submit(&kw_sys_workq, &hold) == 1);
    AWAIT(GET(wk_in));
    CHECK(kw_work_submit(&kw_sys_workq, &item) == 1);
    CHECK(kw_work_purge_range(FROM(&item) + 1u, FROM(&item) + 2u) == 0 && item.pending);
    CHECK(kw_work_purge_range(FROM(&item), FROM(&item) + 1u) == 1 && !item.pending);
    CHECK(kw_work_submit(&kw_sys_workq, &item) == 1);
    CHECK(kw_work_purge_range((uintptr_t)fw_work, (uintptr_t)fw_work + 1u) == 1 && !item.pending);
    CHECK(kw_work_purge_range(FROM(&hold), FROM(&hold) + 1u) == -1);
    CHECK(kw_work_purge_range((uintptr_t)mod_work, (uintptr_t)mod_work + 1u) == -1);
    PUT(wk_go, 1);
    CHECK(kw_workq_flush(&kw_sys_workq, KW_FOREVER) == KW_OK);
}

/* ---- an item whose worker has been woken --------------------------------- */
static void test_work_handed(void)
{
    static kw_work_t item;
    uintptr_t lo = FROM(&item), hi = BEHIND(&item, sizeof(item));
    uint32_t before = GET(fw_runs);

    kw_work_init(&item, fw_work);
    AWAIT(GET(kw_sys_workq.thread.waitq) == &kw_sys_workq.queue.waitq);
    CHECK(kw_work_purge_range(lo, hi) == 0);            /* the worker waits with empty hands */
    CHECK(kw_thread_suspend(&kw_sys_workq.thread) == KW_OK);
    CHECK(kw_work_submit(&kw_sys_workq, &item) == 1);   /* the worker is woken, but parked */
    CHECK(kw_work_purge_range(lo, hi) == -1);           /* takes the item back, but cannot know what the worker holds */
    CHECK(!item.pending);
    (void)kw_thread_sleep(3);
    CHECK(kw_work_purge_range(lo, hi) == -1 && GET(fw_runs) == before);
    CHECK(kw_thread_resume(&kw_sys_workq.thread) == KW_OK);
    CHECK(purge_work(lo, hi) == 0 && GET(fw_runs) == before);
}

/* ---- mutexes ----------------------------------------------------------- */
static kw_mutex_t fw_mutex, m2;
static volatile uint32_t held, let_go;

static void mutex_user(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
    PUT(held, 1);
    while (!GET(let_go))
        (void)kw_thread_sleep(1);
    (void)kw_mutex_unlock(&fw_mutex);
    (void)kw_thread_sleep(KW_FOREVER);
}

static void test_mutex_count(void)
{
    const kw_thread_t *me = kw_thread_self();
    static kw_cond_t c;

    kw_mutex_init(&fw_mutex);
    kw_mutex_init(&m2);
    kw_cond_init(&c);
    CHECK(me->mutexes == 0u);
    CHECK(kw_mutex_lock(&fw_mutex, KW_NO_WAIT) == KW_OK && me->mutexes == 1u);
    CHECK(kw_mutex_lock(&fw_mutex, KW_FOREVER) == KW_OK && me->mutexes == 1u);      /* nested: one mutex */
    CHECK(kw_mutex_lock(&m2, KW_FOREVER) == KW_OK && me->mutexes == 2u);
    CHECK(kw_cond_wait(&c, &fw_mutex, 3) == KW_ETIMEOUT && me->mutexes == 2u);      /* released and taken again */
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_OK && me->mutexes == 2u);
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_OK && me->mutexes == 1u);
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_EPERM && me->mutexes == 1u);
    CHECK(kw_mutex_unlock(&m2) == KW_OK && me->mutexes == 0u);
    /* handed over by another thread, and not taken in time */
    PUT(held, 0);
    PUT(let_go, 0);
    start(3, mutex_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));
    CHECK(kw_mutex_lock(&fw_mutex, KW_NO_WAIT) == KW_EAGAIN && me->mutexes == 0u);
    CHECK(kw_mutex_lock(&fw_mutex, 3) == KW_ETIMEOUT && me->mutexes == 0u);
    CHECK(GET(th[3].mutexes) == 1u);
    PUT(let_go, 1);
    CHECK(kw_mutex_lock(&fw_mutex, AWAIT_TICKS) == KW_OK && me->mutexes == 1u);
    AWAIT(GET(th[3].mutexes) == 0u);
    CHECK(kw_mutex_unlock(&fw_mutex) == KW_OK && me->mutexes == 0u);
    CHECK(kw_thread_abort(&th[3]) == KW_OK);
    join(3);
}

static void test_scan_mutex_holder(void)
{
    uintptr_t lo = FROM(&th[3]), hi = BEHIND(&th[3], sizeof(th[3]));
    uint32_t i;

    kw_mutex_init(&fw_mutex);
    PUT(held, 0);
    PUT(let_go, 0);
    start(3, mutex_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));                                   /* nobody waits for the mutex */
    for (i = 0; i < 10; i++) {
        CHECK(kw_thread_scan_range(lo, hi, 1) == 1u && kw_thread_state(&th[3]) != KW_THREAD_DEAD);
        (void)kw_thread_sleep(1);
    }
    CHECK(kw_mutex_lock(&fw_mutex, 3) == KW_ETIMEOUT);  /* somebody has waited */
    CHECK(kw_thread_scan_range(lo, hi, 1) == 1u && kw_thread_state(&th[3]) != KW_THREAD_DEAD);
    PUT(let_go, 1);
    CHECK(kw_mutex_lock(&fw_mutex, AWAIT_TICKS) == KW_OK);
    CHECK(clean(lo, hi, AWAIT_TICKS));                  /* its count is back at 0 */
    join(3);
    /* waiting for a mutex is not owning one: it goes, and the mutex forgets it */
    start(3, mutex_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(fw_mutex.nwait) == 1u);
    CHECK(clean(lo, hi, AWAIT_TICKS));
    join(3);
    CHECK(fw_mutex.nwait == 0u && kw_mutex_unlock(&fw_mutex) == KW_OK && !fw_mutex.owner);
}

static volatile uint32_t releases;

static void spared_user(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
    (void)kw_mutex_lock(&m2, KW_FOREVER);
    PUT(held, 1);
    while (!GET(let_go)) {
        if (NCORES > 1)
            (void)kw_tick_get();        /* on its core all the time */
        else
            (void)kw_thread_sleep(1);
    }
    (void)kw_mutex_unlock(&fw_mutex);
    COUNT(releases);
    (void)kw_mutex_unlock(&m2);
    COUNT(releases);
    (void)kw_thread_sleep(KW_FOREVER);
}

/* One scan is enough. Many of them may never meet a thread without a mutex that uses one in step with the tick. */
static void test_scan_spared(void)
{
    kw_mutex_init(&fw_mutex);
    kw_mutex_init(&m2);
    PUT(held, 0);
    PUT(let_go, 0);
    PUT(releases, 0);
    start(3, spared_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));
    CHECK(kw_thread_scan_range(FROM(&th[3]), BEHIND(&th[3], sizeof(th[3])), 1) == 1u);
    (void)kw_thread_sleep(5);
    CHECK(kw_thread_state(&th[3]) != KW_THREAD_DEAD && kw_mutex_lock(&m2, KW_NO_WAIT) == KW_EAGAIN);
    PUT(let_go, 1);
    join(3);
    CHECK(GET(releases) == 1u && !fw_mutex.owner && !m2.owner);
    /* contended: the mutex goes to the one that waits, and the count is right again */
    PUT(held, 0);
    PUT(let_go, 0);
    start(3, spared_user, NULL, 9, KW_AFFINITY_ANY);
    AWAIT(GET(held));
    CHECK(kw_thread_scan_range(FROM(&th[3]), BEHIND(&th[3], sizeof(th[3])), 1) == 1u);
    CHECK(kw_mutex_lock(&m2, 3) == KW_ETIMEOUT);
    PUT(let_go, 1);
    CHECK(kw_mutex_lock(&m2, AWAIT_TICKS) == KW_OK && kw_thread_self()->mutexes == 1u);
    join(3);
    CHECK(kw_mutex_unlock(&m2) == KW_OK && GET(releases) == 2u);
}

static void hot_user(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_mutex_lock(&fw_mutex, KW_FOREVER);
        (void)kw_mutex_unlock(&fw_mutex);
    }
}

static void test_scan_hot_mutex(void)
{
    uintptr_t lo = FROM(&th[3]), hi = BEHIND(&th[3], sizeof(th[3]));
    uint32_t round, bad = 0;

    for (round = 0; round < 300 && !kw_test_failures; round++) {
        kw_mutex_init(&fw_mutex);
        start(3, hot_user, NULL, 11, KW_AFFINITY_ANY);
        if (round & 1u)
            (void)kw_thread_sleep(1);
        AWAIT(kw_thread_scan_range(lo, hi, 1) == 0u);
        bad += fw_mutex.owner != NULL;
        join(3);
    }
    CHECK(bad == 0);
}

/* ---- timers ------------------------------------------------------------ */
static volatile uint32_t long_in, long_go, short_ran;

static void long_cb(void *arg)
{
    PUT(long_in, 1);
    while (!GET(long_go))
        usleep(50);
    if (arg)
        (void)kw_timer_start((kw_timer_t *)arg, 1000000, 0);
    PUT(long_in, 0);
}

static void short_cb(void *arg) { (void)arg; PUT(short_ran, 1); }
static void long_release(void *arg) { (void)arg; usleep(4000); PUT(long_go, 1); }

static void test_two_callbacks(void)
{
    static kw_timer_t tl, ts;
    uint32_t round;

    if (NCORES < 3)
        return;                         /* the tick core in the long callback, this thread, the one that ends it */
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(1)) == KW_OK);
    for (round = 0; round < 10; round++) {
        const uint32_t again = round & 1u;      /* the long one starts its timer again before it returns */
        PUT(long_in, 0);
        PUT(long_go, 0);
        PUT(short_ran, 0);
        kw_timer_init(&tl, long_cb, again ? &tl : NULL);
        kw_timer_init(&ts, short_cb, NULL);
        CHECK(kw_timer_start(&tl, 1, 0) == KW_OK);
        while (!GET(long_in))           /* it runs on the tick core and stops the time: no sleep here */
            usleep(50);
        CHECK(kw_timer_start(&ts, 1, 0) == KW_OK);
        kw_tick_advance(2);             /* the second callback, on this core */
        CHECK(GET(short_ran) == 1u && GET(long_in) == 1u);
        start(2, long_release, NULL, 5, KW_CORE(2));
        CHECK(kw_timer_purge_range(FROM(&tl), BEHIND(&tl, sizeof(tl))) == again);
        CHECK(GET(long_go) == 1u && GET(long_in) == 0u && !tl.to.active);
        join(2);
    }
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* Objects of the firmware that lead into the module only by a function. Their owner on another core may give up the memory
 * as soon as he has stopped them, so the purge must be done with an object before it lets go of the lock under which it
 * has found it. */
static volatile uint32_t reuse_stop, reuse_rounds, reuse_bad;
static void outside_cb(void *arg) { (void)arg; }

static void timer_reuser(void *arg)
{
    kw_timer_t tm;
    kw_node_t other;                    /* what a wrong removal from a list would write to */
    uint32_t i;

    (void)arg;
    while (!GET(reuse_stop)) {
        kw_timer_init(&tm, outside_cb, NULL);
        (void)kw_timer_start(&tm, 1000000, 7);
        for (i = 0; i < reuse_rounds % 64u; i++)
            kw_arch_cpu_relax();
        (void)kw_timer_stop(&tm);
        tm.to.active = 1;               /* the memory is something else now */
        tm.to.node.next = tm.to.node.prev = &other;
        other.next = other.prev = &tm.to.node;
        PUT(tm.period, 0x5A5A5A5Au);
        for (i = 0; i < 200u; i++)
            kw_arch_cpu_relax();
        if (GET(tm.period) != 0x5A5A5A5Au || GET(other.next) != &tm.to.node)
            COUNT(reuse_bad);
        COUNT(reuse_rounds);
    }
}

static void test_purge_reused_timer(void)
{
    const uintptr_t fn = (uintptr_t)outside_cb;

    if (NCORES < 2)
        return;
    PUT(reuse_stop, 0);
    PUT(reuse_rounds, 0);
    PUT(reuse_bad, 0);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    start(0, timer_reuser, NULL, 10, KW_CORE(NCORES - 1u));
    while (GET(reuse_rounds) < 20000u && !GET(reuse_bad))
        (void)kw_timer_purge_range(fn, fn + 1u);
    PUT(reuse_stop, 1);
    join(0);
    CHECK(reuse_bad == 0);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* The worker is busy with a handler that waits, so items stay in the queue until somebody takes them back. */
static kw_sem_t busy_end;
static void busy_work(kw_work_t *w) { (void)w; (void)kw_sem_take(&busy_end, KW_FOREVER); }
static void outside_work(kw_work_t *w) { (void)w; }
static void returned_work(kw_work_t *w) { (void)w; }

static void work_reuser(void *arg)
{
    kw_workq_t *wq = (kw_workq_t *)arg;
    kw_work_t w;
    uint32_t i;

    while (!GET(reuse_stop)) {
        kw_work_init(&w, outside_work);
        (void)kw_work_submit(wq, &w);
        for (i = 0; i < reuse_rounds % 64u; i++)
            kw_arch_cpu_relax();
        (void)kw_work_cancel(wq, &w);                   /* 0: the purge has it already */
        kw_work_init(&w, returned_work);
        (void)kw_work_submit(wq, &w);
        for (i = 0; i < 200u; i++)
            kw_arch_cpu_relax();
        if (!GET(w.pending) || kw_work_cancel(wq, &w) != 1)
            COUNT(reuse_bad);                           /* taken for the one that was there before */
        COUNT(reuse_rounds);
    }
}

static void test_purge_reused_work(void)
{
    static kw_workq_t wq;
    static uint32_t wq_stack[1024];
    static kw_work_t busy;
    const uintptr_t fn = (uintptr_t)outside_work;

    if (NCORES < 2)
        return;
    PUT(reuse_stop, 0);
    PUT(reuse_rounds, 0);
    PUT(reuse_bad, 0);
    kw_sem_init(&busy_end, 0, 1);
    CHECK(kw_workq_start(&wq, "reuse", wq_stack, sizeof(wq_stack), 9, KW_AFFINITY_ANY) == KW_OK);
    kw_work_init(&busy, busy_work);
    CHECK(kw_work_submit(&wq, &busy) == 1);
    AWAIT(GET(wq.running) == busy_work && GET(wq.thread.waitq) == &busy_end.waitq);
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    start(0, work_reuser, &wq, 10, KW_CORE(NCORES - 1u));
    while (GET(reuse_rounds) < 20000u && !GET(reuse_bad))
        (void)kw_work_purge_range(fn, fn + 1u);
    PUT(reuse_stop, 1);
    join(0);
    CHECK(reuse_bad == 0);
    kw_sem_give(&busy_end);
    CHECK(kw_workq_flush(&wq, AWAIT_TICKS) == KW_OK);
    CHECK(kw_thread_abort(&wq.thread) == KW_OK && kw_thread_join(&wq.thread, AWAIT_TICKS) == KW_OK);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

static struct { kw_timer_t tm; } tblk;

static void status_waiter(void *arg) { PUT(*(uint32_t *)arg, kw_timer_status_sync(&tblk.tm)); }

static void test_timer_status(void)
{
    uint32_t got[2] = { 99, 99 }, round;

    for (round = 0; round < 2; round++) {
        kw_timer_init(&tblk.tm, NULL, NULL);
        CHECK(kw_timer_start(&tblk.tm, 1000000, 0) == KW_OK);
        start(0, status_waiter, &got[0], 8, KW_AFFINITY_ANY);
        start(1, status_waiter, &got[1], 9, KW_AFFINITY_ANY);
        AWAIT(GET(th[0].waitq) == &tblk.tm.waitq && GET(th[1].waitq) == &tblk.tm.waitq);
        if (round == 0) {               /* the end of the time: the more urgent waiter gets the count */
            CHECK(kw_timer_start(&tblk.tm, 1, 0) == KW_OK);
            join(0);
            join(1);
            CHECK(got[0] == 1u && got[1] == 0u && kw_timer_status_get(&tblk.tm) == 0u);
        } else {                        /* stopped before: there is nothing to count */
            CHECK(kw_timer_purge_range(FROM(&tblk), BEHIND(&tblk, sizeof(tblk))) == 1u);
            memset(&tblk, 0x5A, sizeof(tblk));
            join(0);
            join(1);
            CHECK(got[0] == 0u && got[1] == 0u);
        }
    }
    kw_timer_init(&tblk.tm, NULL, NULL);
    CHECK(kw_timer_status_sync(&tblk.tm) == 0u);        /* does not run */
}

/* ---- a waiter that has been woken and has not run ---------------------- */
enum { W_GIVEN, W_TIMEOUT, W_MUTEX, W_RWLOCK, W_PIPE, W_POLL, W_TIMER, W_KINDS };
static struct {
    uint32_t pad[16];
    kw_sem_t sem;
    kw_mutex_t m;
    kw_rwlock_t rw;
    kw_timer_t tm;
    kw_pipe_t pipe;
    uint8_t pbuf[8];
    uint32_t pad2[16];
} wblk;
static volatile int wgot, whog_in, whog_stop;
#define W_TICKS 1000000u                /* until its wait times out: the test moves the time */

static void wforeign(void *arg)
{
    kw_poll_event_t e;
    uint8_t b;
    int r;

    switch ((uintptr_t)arg) {
    case W_GIVEN:   r = kw_sem_take(&wblk.sem, KW_FOREVER); break;
    case W_TIMEOUT: r = kw_sem_take(&wblk.sem, W_TICKS); break;
    case W_MUTEX:   r = kw_mutex_lock(&wblk.m, W_TICKS); break;             /* gives up: looks at the owner again */
    case W_RWLOCK:  r = kw_rwlock_write_lock(&wblk.rw, W_TICKS); break;     /* gives up: lets readers in */
    case W_PIPE:    r = kw_pipe_read(&wblk.pipe, &b, 1, W_TICKS); break;    /* looks into the pipe again */
    case W_POLL:
        kw_poll_event_init(&e, KW_POLL_SEM, &wblk.sem, 0);
        r = kw_poll(&e, 1, W_TICKS);                                        /* unregisters, looks again */
        break;
    default:        r = (int)kw_timer_status_sync(&wblk.tm); break;
    }
    PUT(wgot, r);
}

static void whog(void *arg)
{
    (void)arg;
    PUT(whog_in, 1);
    while (!GET(whog_stop))
        (void)kw_tick_get();
}

/* Every object in its first state; the mutex, read-write lock or timer is taken or runs, so that the waiter waits. */
static void wblk_init(uintptr_t kind)
{
    memset(&wblk, 0, sizeof(wblk));
    kw_sem_init(&wblk.sem, 0, 1);
    kw_mutex_init(&wblk.m);
    kw_rwlock_init(&wblk.rw);
    kw_timer_init(&wblk.tm, NULL, NULL);
    kw_pipe_init(&wblk.pipe, wblk.pbuf, sizeof(wblk.pbuf));
    if (kind == W_MUTEX)
        CHECK(kw_mutex_lock(&wblk.m, KW_FOREVER) == KW_OK);
    if (kind == W_RWLOCK)
        CHECK(kw_rwlock_read_lock(&wblk.rw, KW_FOREVER) == KW_OK);
    if (kind == W_TIMER)
        CHECK(kw_timer_start(&wblk.tm, 1000000, 0) == KW_OK);
}

static void wblk_let_go(uintptr_t kind)
{
    if (kind == W_MUTEX)
        CHECK(kw_mutex_unlock(&wblk.m) == KW_OK);
    if (kind == W_RWLOCK)
        CHECK(kw_rwlock_unlock(&wblk.rw) == KW_OK);
}

static void test_scan_woken(void)
{
    uintptr_t lo = FROM(&wblk), hi = BEHIND(&wblk, sizeof(wblk)), kind;

    for (kind = 0; kind < W_KINDS && !kw_test_failures; kind++) {
        uint32_t i, changed = 0;
        int quiet;

        PUT(whog_in, 0);
        PUT(whog_stop, 0);
        PUT(wgot, -99);
        wblk_init(kind);
        start(0, wforeign, (void *)kind, 20, KW_CORE(0));
        AWAIT(kw_thread_scan_range(lo, hi, 0) == 1u);       /* it waits */
        start(1, whog, NULL, 15, KW_CORE(0));
        AWAIT(GET(whog_in));                                /* from here on it gets no CPU time */
        if (kind == W_GIVEN)
            CHECK(kw_sem_give(&wblk.sem) == KW_OK);
        else if (kind != W_TIMER)
            kw_tick_advance(W_TICKS);
        CHECK(kind == W_TIMER || GET(th[0].state) == KW_THREAD_READY);
        /* It still counts, except the waiter of the timer: that one is done with the object at its wake-up, and
         * the memory may go while it has not run. */
        quiet = clean(lo, hi, 12);
        CHECK(quiet == (kind == W_TIMER));
        CHECK(GET(wgot) == -99);
        if (quiet)
            memset(&wblk, 0x5A, sizeof(wblk));
        wblk_let_go(kind);
        PUT(whog_stop, 1);
        if (!quiet) {
            CHECK(clean(lo, hi, AWAIT_TICKS));
            memset(&wblk, 0x5A, sizeof(wblk));
        }
        join(1);
        join(0);
        for (i = 0; i < sizeof(wblk) / sizeof(uint32_t); i++)
            changed += ((const uint32_t *)(const void *)&wblk)[i] != 0x5A5A5A5Au;
        CHECK(changed == 0);                                /* nobody has written to the freed memory */
        CHECK(GET(wgot) == (kind == W_GIVEN || kind == W_TIMER ? 0 : KW_ETIMEOUT));
    }
}

/* The same without a pause: the memory goes at the first moment at which nobody counts any more, while the waiter is
 * on its way out of a wait that has timed out. The scan stands in the queue for the kernel lock all the time, so it
 * gets in wherever the waiter gives the lock back. */
static void test_scan_give_up(void)
{
    static const uint8_t kinds[] = { W_TIMEOUT, W_MUTEX, W_RWLOCK, W_PIPE, W_POLL };
    uintptr_t lo = FROM(&wblk), hi = BEHIND(&wblk, sizeof(wblk));
    uint32_t round, i, changed = 0, given_up = 0;

    if (NCORES < 2)
        return;
    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    for (round = 0; round < 40u * sizeof(kinds); round++) {
        const uintptr_t kind = kinds[round % sizeof(kinds)];

        PUT(wgot, -99);
        wblk_init(kind);
        start(0, wforeign, (void *)kind, 9, KW_CORE(1));
        AWAIT(kw_thread_scan_range(lo, hi, 0) == 1u);
        kw_tick_advance(W_TICKS);
        while (kw_thread_scan_range(lo, hi, 0)) { }
        memset(&wblk, 0x5A, sizeof(wblk));
        if (kind == W_MUTEX) {          /* this thread forgets the mutex that it owned; an unlock would take time */
            runner_thread.owned = NULL;
            runner_thread.mutexes--;
        }
        for (i = 0; i < 20000u && GET(wgot) == -99; i++)    /* it may hang in the freed memory */
            usleep(50);
        given_up += GET(wgot) == KW_ETIMEOUT;
        for (i = 0; i < sizeof(wblk) / sizeof(uint32_t); i++)
            changed += ((const uint32_t *)(const void *)&wblk)[i] != 0x5A5A5A5Au;
        if (changed)                    /* the waiter may hang in there with the kernel lock: no call returns */
            break;
        join(0);
    }
    CHECK(changed == 0);
    if (changed)
        exit(1);
    CHECK(given_up == round);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* A waiter that gets what it waits for leaves no trace in the count of the waiters. */
static void test_waiter_count(void)
{
    static const uint8_t kinds[] = { W_GIVEN, W_MUTEX, W_RWLOCK, W_PIPE };
    uint32_t i;

    for (i = 0; i < sizeof(kinds); i++) {
        const uintptr_t kind = kinds[i];
        const uint32_t *nwait = kind == W_GIVEN ? &wblk.sem.nwait : kind == W_MUTEX ? &wblk.m.nwait :
                                kind == W_RWLOCK ? &wblk.rw.nwait : &wblk.pipe.nwait;

        PUT(wgot, -99);
        wblk_init(kind);
        start(0, wforeign, (void *)kind, 9, KW_AFFINITY_ANY);
        AWAIT(kw_thread_state(&th[0]) == KW_THREAD_BLOCKED && GET(*nwait) == 1u);
        if (kind == W_GIVEN)
            CHECK(kw_sem_give(&wblk.sem) == KW_OK);
        if (kind == W_PIPE)
            CHECK(kw_pipe_write(&wblk.pipe, "x", 1, KW_NO_WAIT) == 1);
        wblk_let_go(kind);
        join(0);
        CHECK(GET(wgot) == (kind == W_PIPE ? 1 : KW_OK) && GET(*nwait) == 0u);
        CHECK(kind != W_MUTEX || wblk.m.owner == &th[0]);
        CHECK(kind != W_RWLOCK || wblk.rw.writer == &th[0]);
    }
}

/* ---- the list of threads ----------------------------------------------- */
static void test_thread_list(void)
{
    static char name[24] = "a-name-of-20-letters";
    kw_thread_info_t info[8];
    kw_core_info_t ci;
    uint32_t n, i, found = 0, unnamed = 0;

    CHECK(kw_thread_create(&th[2], name, sleeper, NULL, stacks[2], sizeof(stacks[2]), 9, KW_AFFINITY_ANY) == KW_OK);
    CHECK(kw_thread_create(&th[3], NULL, sleeper, NULL, stacks[3], sizeof(stacks[3]), 9, KW_AFFINITY_ANY) == KW_OK);
    AWAIT(kw_thread_state(&th[2]) == KW_THREAD_SLEEPING && kw_thread_state(&th[3]) == KW_THREAD_SLEEPING);
    n = kw_thread_list(info, 8);
    CHECK(n == 4u);                                         /* with this thread and the system work queue */
    name[0] = 'X';
    for (i = 0; i < n; i++) {
        if (info[i].thread == &th[2]) {
            CHECK(strcmp(info[i].name, "a-name-of-20-le") == 0);
            CHECK(info[i].stack_unused == kw_thread_stack_unused(&th[2]));  /* found in many slices */
            found++;
        }
        unnamed += info[i].thread == &th[3] && strcmp(info[i].name, "") == 0;
    }
    CHECK(found == 1u && unnamed == 1u);
    CHECK(kw_thread_list(info, 1) == 1u);
    /* a stack that is used up to its end */
    stacks[2][1] = 0;
    CHECK(kw_thread_list(info, 8) == n && kw_thread_stack_unused(&th[2]) == 0u);
    for (i = 0; i < n; i++)
        CHECK(info[i].thread != &th[2] || info[i].stack_unused == 0u);
    CHECK(kw_thread_abort(&th[2]) == KW_OK && kw_thread_abort(&th[3]) == KW_OK);
    join(2);
    join(3);
    kw_sched_lock();
    CHECK(kw_core_get_info(kw_core_id(), &ci) == KW_OK && strcmp(ci.current_name, "runner") == 0);
    kw_sched_unlock();
}

static volatile uint32_t churn_stop, churned;

/* Threads that end all the time, and whose memory is gone at once, name included. */
static void churn(void *arg)
{
    struct block { kw_thread_t t; char name[16]; uint32_t stack[1024]; } *b;

    (void)arg;
    while (!GET(churn_stop)) {
        b = (struct block *)malloc(sizeof(*b));
        strcpy(b->name, "short-lived");
        if (kw_thread_create(&b->t, b->name, nop_cb, NULL, b->stack, sizeof(b->stack), 9, KW_AFFINITY_ANY) != KW_OK)
            break;
        (void)kw_thread_join(&b->t, KW_FOREVER);
        memset(b, 0x5A, sizeof(*b));    /* somebody else uses the memory for a while */
        usleep(100);
        free(b);
        COUNT(churned);
    }
}

static void test_thread_list_ends(void)
{
    kw_thread_info_t info[8];
    uint32_t round, i, n, bad = 0, met = 0;

    PUT(churn_stop, 0);
    PUT(churned, 0);
    for (i = 1; i < 4u; i++)            /* their stacks are searched first: time for the others to end */
        start((int)i, sleeper, NULL, 9, KW_AFFINITY_ANY);
    start(0, churn, NULL, 10, KW_AFFINITY_ANY);
    AWAIT(GET(churned) > 3u);
    for (round = 0; round < 20000000u && GET(churned) < 500u && bad < 3u; round++) {
        n = kw_thread_list(info, 8);
        for (i = 0; i < n; i++) {
            if (strcmp(info[i].name, "runner") == 0 || strcmp(info[i].name, "sysworkq") == 0 ||
                strcmp(info[i].name, "t") == 0)
                continue;
            met++;
            bad += strcmp(info[i].name, "short-lived") != 0 || info[i].stack_unused >= info[i].stack_size;
        }
        if (NCORES == 1)
            kw_thread_yield();
    }
    CHECK(bad == 0 && (NCORES == 1 || met > 0));
    PUT(churn_stop, 1);
    join(0);
    for (i = 1; i < 4u; i++) {
        CHECK(kw_thread_abort(&th[i]) == KW_OK);
        join((int)i);
    }
}

void kw_test_area_init(void) { CHECK(kw_sys_workq_start() == KW_OK); }

KW_TESTS_BEGIN
    KW_TEST(test_module_range)
    KW_TEST(test_range_borders)
    KW_TEST(test_work_handed)
    KW_TEST(test_mutex_count)
    KW_TEST(test_scan_mutex_holder)
    KW_TEST(test_scan_spared)
    KW_TEST(test_scan_hot_mutex)
    KW_TEST(test_two_callbacks)
    KW_TEST(test_purge_reused_timer)
    KW_TEST(test_purge_reused_work)
    KW_TEST(test_timer_status)
    KW_TEST(test_scan_woken)
    KW_TEST(test_scan_give_up)
    KW_TEST(test_waiter_count)
    KW_TEST(test_thread_list)
    KW_TEST(test_thread_list_ends)
KW_TESTS_END
