/* kw-rtos host tests. Runs the real kernel on the simulation port. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "kw/kw.h"
#include "kw/kw_fw.h"
#include "kw_port.h"

#define NCORES KW_CFG_NUM_CORES
#define STACK_WORDS 256
#define MAX_THREADS 128

static int failures, checks;
#define CHECK(cond) do { \
        checks++; \
        if (!(cond)) { \
            failures++; \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static kw_thread_t threads[MAX_THREADS];
static uint32_t stacks[MAX_THREADS][STACK_WORDS];
static uint32_t nthreads;

static kw_thread_t *spawn(const char *name, void (*fn)(void *), void *arg,
                          uint8_t prio, uint32_t affinity)
{
    kw_thread_t *t;
    if (nthreads >= MAX_THREADS) {
        printf("out of test threads\n");
        exit(2);
    }
    t = &threads[nthreads];
    if (kw_thread_create(t, name, fn, arg, stacks[nthreads], sizeof(stacks[0]),
                         prio, affinity) != KW_OK) {
        printf("thread create failed\n");
        exit(2);
    }
    nthreads++;
    return t;
}

static kw_sem_t done;
static void wait_done(int n)
{
    while (n--)
        CHECK(kw_sem_take(&done, 20000) == KW_OK);
}

/* ---- 1. semaphore, timeout, sleep -------------------------------------- */
static void test_sem_timeout(void)
{
    kw_sem_t s;
    kw_tick_t t0;

    kw_sem_init(&s, 0, 1);
    CHECK(kw_sem_take(&s, KW_NO_WAIT) == KW_EAGAIN);
    t0 = kw_tick_get();
    CHECK(kw_sem_take(&s, 20) == KW_ETIMEOUT);
    CHECK(kw_tick_get() - t0 >= 20);
    CHECK(kw_sem_give(&s) == KW_OK);
    CHECK(kw_sem_give(&s) == KW_EAGAIN);        /* max reached */
    CHECK(kw_sem_take(&s, 20) == KW_OK);

    t0 = kw_tick_get();
    CHECK(kw_thread_sleep(10) == KW_OK);
    CHECK(kw_tick_get() - t0 >= 10);
    t0 = kw_tick_get();
    CHECK(kw_thread_sleep_until(t0 + 7) == KW_OK);
    CHECK(kw_tick_get() >= t0 + 7);
}

/* ---- 2. all cores run threads at the same time ------------------------- */
static int active, max_active;
static uint32_t cores_seen;

static void parallel_worker(void *arg)
{
    kw_tick_t end;
    int a;
    (void)arg;
    a = __atomic_add_fetch(&active, 1, __ATOMIC_SEQ_CST);
    end = kw_tick_get() + 40;
    while (kw_tick_get() < end) {
        int m = __atomic_load_n(&max_active, __ATOMIC_SEQ_CST);
        a = __atomic_load_n(&active, __ATOMIC_SEQ_CST);
        while (a > m && !__atomic_compare_exchange_n(&max_active, &m, a, 0,
                                                    __ATOMIC_SEQ_CST,
                                                    __ATOMIC_SEQ_CST)) { }
        __atomic_or_fetch(&cores_seen, 1u << kw_core_id(), __ATOMIC_SEQ_CST);
    }
    __atomic_sub_fetch(&active, 1, __ATOMIC_SEQ_CST);
    kw_sem_give(&done);
}

static void test_parallel(void)
{
    int i;
    for (i = 0; i < NCORES; i++)
        spawn("par", parallel_worker, NULL, 12, KW_AFFINITY_ANY);
    wait_done(NCORES);
    CHECK(max_active == NCORES);
    CHECK(cores_seen == (NCORES == 32 ? 0xFFFFFFFFu : (1u << NCORES) - 1u));
}

/* ---- 3. mutex mutual exclusion under contention ------------------------ */
static kw_mutex_t mtx;
static volatile uint32_t shared_counter;
#define MUTEX_THREADS 8
#define MUTEX_ITERS 3000

static void mutex_worker(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < MUTEX_ITERS; i++) {
        uint32_t v;
        kw_mutex_lock(&mtx, KW_FOREVER);
        kw_mutex_lock(&mtx, KW_FOREVER);        /* recursive */
        v = shared_counter;
        if ((i & 63) == 0)
            kw_thread_yield();
        shared_counter = v + 1;
        kw_mutex_unlock(&mtx);
        kw_mutex_unlock(&mtx);
    }
    kw_sem_give(&done);
}

static void test_mutex(void)
{
    int i;
    kw_mutex_init(&mtx);
    shared_counter = 0;
    for (i = 0; i < MUTEX_THREADS; i++)
        spawn("mtx", mutex_worker, NULL, (uint8_t)(12 + (i & 1)),
              KW_AFFINITY_ANY);
    wait_done(MUTEX_THREADS);
    CHECK(shared_counter == MUTEX_THREADS * MUTEX_ITERS);
    CHECK(kw_mutex_unlock(&mtx) == KW_EPERM);
    CHECK(mtx.owner == NULL);
}

/* ---- 4. message queue: blocking producers / consumers ------------------ */
static kw_msgq_t mq;
static uint32_t mq_buf[4];
static uint32_t mq_sum;
#define MQ_ITEMS 1500

static void producer(void *arg)
{
    uint32_t base = (uint32_t)(uintptr_t)arg, i;
    for (i = 1; i <= MQ_ITEMS; i++) {
        uint32_t v = base + i;
        CHECK(kw_msgq_send(&mq, &v, KW_FOREVER) == KW_OK);
    }
    kw_sem_give(&done);
}

static void consumer(void *arg)
{
    uint32_t v, sum = 0;
    (void)arg;
    for (;;) {
        CHECK(kw_msgq_recv(&mq, &v, KW_FOREVER) == KW_OK);
        if (v == 0)
            break;
        sum += v;
    }
    __atomic_add_fetch(&mq_sum, sum, __ATOMIC_SEQ_CST);
    kw_sem_give(&done);
}

static void test_msgq(void)
{
    uint32_t zero = 0, v, expect;
    kw_msgq_init(&mq, mq_buf, sizeof(mq_buf[0]), 4);
    CHECK(kw_msgq_recv(&mq, &v, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_msgq_recv(&mq, &v, 5) == KW_ETIMEOUT);
    spawn("prod", producer, (void *)(uintptr_t)1000, 12, KW_AFFINITY_ANY);
    spawn("prod", producer, (void *)(uintptr_t)5000, 13, KW_AFFINITY_ANY);
    spawn("cons", consumer, NULL, 12, KW_AFFINITY_ANY);
    spawn("cons", consumer, NULL, 11, KW_AFFINITY_ANY);
    wait_done(2);                               /* producers */
    kw_msgq_send(&mq, &zero, KW_FOREVER);
    kw_msgq_send(&mq, &zero, KW_FOREVER);
    wait_done(2);                               /* consumers */
    expect = MQ_ITEMS * 1000u + MQ_ITEMS * 5000u +
             2u * (MQ_ITEMS * (MQ_ITEMS + 1u) / 2u);
    CHECK(mq_sum == expect);
    CHECK(kw_msgq_count(&mq) == 0);
}

/* ---- 5. event flags ---------------------------------------------------- */
static kw_evt_t evt;
static volatile int evt_woke;
static uint32_t evt_got;

static void evt_waiter(void *arg)
{
    (void)arg;
    CHECK(kw_evt_wait(&evt, 0x3, KW_EVT_ALL | KW_EVT_CLEAR, KW_FOREVER,
                      &evt_got) == KW_OK);
    evt_woke = 1;
    kw_sem_give(&done);
}

static void test_evt(void)
{
    uint32_t got = 0;
    kw_evt_init(&evt);
    evt_woke = 0;
    spawn("evt", evt_waiter, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    kw_evt_set(&evt, 0x1);
    kw_thread_sleep(5);
    CHECK(evt_woke == 0);                       /* needs both bits */
    kw_evt_set(&evt, 0x2 | 0x10);
    wait_done(1);
    CHECK(evt_woke == 1 && evt_got == 0x3);
    CHECK(evt.bits == 0x10);                    /* 0x3 consumed */
    CHECK(kw_evt_wait(&evt, 0x30, KW_EVT_ANY, KW_NO_WAIT, &got) == KW_OK);
    CHECK(got == 0x10);
    CHECK(kw_evt_wait(&evt, 0x30, KW_EVT_ALL, 5, &got) == KW_ETIMEOUT);
}

/* ---- 6. strict priority preemption on one core ------------------------- */
static volatile int stop_flag;
static volatile uint32_t low_progress;
static kw_sem_t go;
static volatile int high_ok, high_ran;

static void low_spinner(void *arg)
{
    (void)arg;
    while (!stop_flag) {
        (void)kw_tick_get();
        low_progress++;
    }
    kw_sem_give(&done);
}

static void high_thread(void *arg)
{
    uint32_t before;
    kw_tick_t end;
    (void)arg;
    kw_sem_take(&go, KW_FOREVER);
    high_ran = 1;
    before = low_progress;
    end = kw_tick_get() + 20;
    while (kw_tick_get() < end) { }
    high_ok = (low_progress == before);         /* low never ran meanwhile */
    kw_sem_give(&done);
}

static void test_priority(void)
{
    uint32_t p0;
    stop_flag = 0;
    low_progress = 0;
    high_ok = high_ran = 0;
    kw_sem_init(&go, 0, 1);
    spawn("low", low_spinner, NULL, 20, KW_CORE(0));
    spawn("high", high_thread, NULL, 5, KW_CORE(0));
    kw_thread_sleep(10);
    p0 = low_progress;
    CHECK(p0 > 0);
    kw_sem_give(&go);
    wait_done(1);                               /* high finished */
    CHECK(high_ran && high_ok);
    stop_flag = 1;
    wait_done(1);
}

/* ---- 7. round robin among equal priorities on one core ----------------- */
static volatile uint32_t rr_count[3];

static void rr_spinner(void *arg)
{
    uint32_t idx = (uint32_t)(uintptr_t)arg;
    while (!stop_flag) {
        (void)kw_tick_get();
        rr_count[idx]++;
    }
    kw_sem_give(&done);
}

static void test_round_robin(void)
{
    uint32_t core = NCORES > 1 ? 1 : 0, i;
    stop_flag = 0;
    for (i = 0; i < 3; i++) {
        rr_count[i] = 0;
        spawn("rr", rr_spinner, (void *)(uintptr_t)i, 15, KW_CORE(core));
    }
    kw_thread_sleep(KW_CFG_TIME_SLICE_TICKS * 12);
    stop_flag = 1;
    wait_done(3);
    for (i = 0; i < 3; i++)
        CHECK(rr_count[i] > 0);                 /* nobody starved */
}

/* ---- 8. priority inheritance ------------------------------------------- */
static kw_mutex_t pi_mtx;
static kw_sem_t pi_locked;
static volatile int pi_high_got;
static kw_thread_t *pi_low;

static void pi_low_fn(void *arg)
{
    (void)arg;
    kw_mutex_lock(&pi_mtx, KW_FOREVER);
    kw_sem_give(&pi_locked);
    /* Starved by the medium spinner unless the high waiter boosts us. */
    while (kw_thread_self()->prio != 5) { }
    kw_sem_give(&done);     /* while still boosted: after unlock we are
                             * rightly starved by the medium spinner */
    kw_mutex_unlock(&pi_mtx);
}

static void pi_high_fn(void *arg)
{
    (void)arg;
    CHECK(kw_mutex_lock(&pi_mtx, KW_FOREVER) == KW_OK);
    pi_high_got = 1;
    kw_mutex_unlock(&pi_mtx);
    kw_sem_give(&done);
}

static void test_priority_inheritance(void)
{
    kw_mutex_init(&pi_mtx);
    kw_sem_init(&pi_locked, 0, 1);
    pi_high_got = 0;
    stop_flag = 0;
    pi_low = spawn("pi-low", pi_low_fn, NULL, 20, KW_CORE(0));
    CHECK(kw_sem_take(&pi_locked, 2000) == KW_OK);
    spawn("pi-med", low_spinner, NULL, 15, KW_CORE(0));
    kw_thread_sleep(5);
    spawn("pi-high", pi_high_fn, NULL, 5, KW_CORE(0));
    wait_done(2);                               /* low and high */
    CHECK(pi_high_got == 1);
    CHECK(pi_low->prio == 20);                  /* boost dropped */
    stop_flag = 1;
    wait_done(1);
}

/* ---- 9. software timers ------------------------------------------------ */
static volatile uint32_t periodic_hits, oneshot_hits;
static void periodic_cb(void *arg) { (void)arg; periodic_hits++; }
static void oneshot_cb(void *arg) { (void)arg; oneshot_hits++; }

static void test_timers(void)
{
    kw_timer_t p, o;
    periodic_hits = oneshot_hits = 0;
    kw_timer_init(&p, periodic_cb, NULL);
    kw_timer_init(&o, oneshot_cb, NULL);
    kw_timer_start(&p, 10, 10);
    kw_timer_start(&o, 15, 0);
    kw_thread_sleep(55);
    kw_timer_stop(&p);
    CHECK(periodic_hits == 5);
    CHECK(oneshot_hits == 1);
    kw_thread_sleep(30);
    CHECK(periodic_hits == 5);                  /* stopped */
}

/* ---- 10. affinity is respected ----------------------------------------- */
static volatile int affinity_bad;

static void pinned_fn(void *arg)
{
    uint32_t core = (uint32_t)(uintptr_t)arg;
    int i;
    for (i = 0; i < 300; i++) {
        if (kw_core_id() != core)
            affinity_bad = 1;
        if (i % 3 == 0)
            kw_thread_sleep(1);
        else
            kw_thread_yield();
    }
    kw_sem_give(&done);
}

static void test_affinity(void)
{
    uint32_t n = NCORES < 4 ? NCORES : 4, i;
    affinity_bad = 0;
    for (i = 0; i < n; i++)
        spawn("pin", pinned_fn, (void *)(uintptr_t)(NCORES - 1 - i), 12,
              KW_CORE(NCORES - 1 - i));
    wait_done((int)n);
    CHECK(affinity_bad == 0);
}

/* ---- 11. event framework ----------------------------------------------- */
enum { SIG_PING = KW_SIG_USER, SIG_PONG, SIG_NEWS, SIG_TICK };
typedef struct { kw_event_t super; uint32_t seq; } ball_evt_t;
typedef struct {
    kw_actor_t super;
    kw_actor_t *peer;
    uint32_t hits, news, ticks, entries, exits;
} player_t;

#define RALLY 2000
static player_t ping_ao, pong_ao;
static const kw_event_t *ping_q[8], *pong_q[8];
static uint32_t ao_stack[2][STACK_WORDS];
static void *evt_pool_mem[16][2];
static kw_sem_t rally_done;
static kw_tevent_t tev;

static int st_playing(kw_actor_t *a, const kw_event_t *e);

static int st_waiting(kw_actor_t *a, const kw_event_t *e)
{
    player_t *me = (player_t *)a;
    switch (e->sig) {
    case KW_SIG_ENTRY: me->entries++; return KW_HANDLED;
    case KW_SIG_EXIT:  me->exits++;   return KW_HANDLED;
    case SIG_NEWS:
        me->news++;
        return KW_TRAN(me, st_playing);
    }
    return KW_IGNORED;
}

static int st_playing(kw_actor_t *a, const kw_event_t *e)
{
    player_t *me = (player_t *)a;
    switch (e->sig) {
    case KW_SIG_ENTRY: me->entries++; return KW_HANDLED;
    case KW_SIG_EXIT:  me->exits++;   return KW_HANDLED;
    case SIG_TICK:     me->ticks++;   return KW_HANDLED;
    case SIG_PING:
    case SIG_PONG: {
        uint32_t seq = ((const ball_evt_t *)e)->seq;
        ball_evt_t *b;
        me->hits++;
        if (seq >= RALLY) {
            kw_sem_give(&rally_done);
            return KW_HANDLED;
        }
        b = (ball_evt_t *)kw_event_new(sizeof(*b),
                                       e->sig == SIG_PING ? SIG_PONG : SIG_PING);
        if (b) {
            b->seq = seq + 1;
            kw_actor_post(me->peer, &b->super);
        }
        return KW_HANDLED;
    }
    }
    return KW_IGNORED;
}

static void test_framework(void)
{
    static const kw_event_t news = { SIG_NEWS, 0, 0 };
    ball_evt_t *b;
    void *all[16];
    int i, n = 0;

    kw_sem_init(&rally_done, 0, 1);
    CHECK(kw_fw_pool_add(evt_pool_mem, sizeof(evt_pool_mem[0]), 16) == KW_OK);
    ping_ao.peer = &pong_ao.super;
    pong_ao.peer = &ping_ao.super;
    CHECK(kw_actor_start(&ping_ao.super, "ping", 8, KW_AFFINITY_ANY,
                         ao_stack[0], sizeof(ao_stack[0]), ping_q, 8,
                         st_waiting) == KW_OK);
    CHECK(kw_actor_start(&pong_ao.super, "pong", 8, KW_AFFINITY_ANY,
                         ao_stack[1], sizeof(ao_stack[1]), pong_q, 8,
                         st_waiting) == KW_OK);
    kw_subscribe(&ping_ao.super, SIG_NEWS);
    kw_subscribe(&pong_ao.super, SIG_NEWS);
    kw_thread_sleep(2);
    CHECK(kw_publish(&news) == 0);              /* both go to st_playing */
    kw_thread_sleep(2);

    kw_tevent_init(&tev, &ping_ao.super, SIG_TICK);
    kw_tevent_arm(&tev, 5, 5);

    b = (ball_evt_t *)kw_event_new(sizeof(*b), SIG_PING);
    CHECK(b != NULL);
    if (b) {
        b->seq = 1;
        kw_actor_post(&pong_ao.super, &b->super);
    }
    CHECK(kw_sem_take(&rally_done, 20000) == KW_OK);
    kw_thread_sleep(30);
    kw_tevent_disarm(&tev);
    kw_thread_sleep(2);

    CHECK(ping_ao.hits + pong_ao.hits == RALLY);
    CHECK(ping_ao.news == 1 && pong_ao.news == 1);
    CHECK(ping_ao.entries == 2 && ping_ao.exits == 1);
    CHECK(ping_ao.ticks >= 5);
    /* Every pooled event was returned: the whole pool can be allocated. */
    for (i = 0; i < 16; i++) {
        all[i] = kw_event_new(sizeof(ball_evt_t), SIG_PING);
        if (all[i])
            n++;
    }
    CHECK(n == 16);
    CHECK(kw_event_new(sizeof(ball_evt_t), SIG_PING) == NULL);
    for (i = 0; i < 16; i++)
        kw_event_gc((kw_event_t *)all[i]);
}

/* ---- 12. suspend / resume ---------------------------------------------- */
static volatile uint32_t susp_count;
static kw_sem_t susp_sem;
static volatile int susp_woke;

static void susp_spinner(void *arg)
{
    (void)arg;
    while (!stop_flag) {
        (void)kw_tick_get();
        susp_count++;
    }
    kw_sem_give(&done);
}

static void susp_blocker(void *arg)
{
    (void)arg;
    kw_sem_take(&susp_sem, KW_FOREVER);
    susp_woke = 1;
    kw_sem_give(&done);
}

static void susp_self(void *arg)
{
    (void)arg;
    CHECK(kw_thread_suspend(NULL) == KW_OK);    /* parks itself */
    susp_woke = 2;
    kw_sem_give(&done);
}

static void test_suspend_resume(void)
{
    kw_thread_t *t;
    kw_thread_info_t info;
    uint32_t c0;

    /* A running thread (on another core when there is one) stops. */
    stop_flag = 0;
    susp_count = 0;
    t = spawn("susp-run", susp_spinner, NULL, 14, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    CHECK(susp_count > 0);
    CHECK(kw_thread_suspend(t) == KW_OK);
    kw_thread_sleep(3);                         /* let its core switch it out */
    CHECK(kw_thread_state(t) == KW_THREAD_SUSPENDED);
    c0 = susp_count;
    kw_thread_sleep(10);
    CHECK(susp_count == c0);                    /* really not running */
    CHECK(kw_thread_resume(t) == KW_OK);
    kw_thread_sleep(5);
    CHECK(susp_count > c0);
    stop_flag = 1;
    wait_done(1);

    /* A blocked thread stays blocked, then parks when its wait completes. */
    kw_sem_init(&susp_sem, 0, 1);
    susp_woke = 0;
    t = spawn("susp-blk", susp_blocker, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_thread_state(t) == KW_THREAD_BLOCKED);
    CHECK(kw_thread_suspend(t) == KW_OK);
    kw_thread_get_info(t, &info);
    CHECK(info.state == KW_THREAD_BLOCKED && info.suspend_pending);
    kw_sem_give(&susp_sem);
    kw_thread_sleep(5);
    CHECK(susp_woke == 0);
    CHECK(kw_thread_state(t) == KW_THREAD_SUSPENDED);
    CHECK(susp_sem.count == 0);                 /* it did receive the token */
    kw_thread_resume(t);
    wait_done(1);
    CHECK(susp_woke == 1);

    /* Self-suspend. */
    t = spawn("susp-self", susp_self, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    CHECK(kw_thread_state(t) == KW_THREAD_SUSPENDED && susp_woke == 1);
    kw_thread_resume(t);
    wait_done(1);
    CHECK(susp_woke == 2);
    CHECK(kw_thread_suspend(t) == KW_OK || kw_thread_state(t) == KW_THREAD_DEAD);
}

/* ---- 13. join and thread states ---------------------------------------- */
static kw_sem_t join_gate;

static void join_target(void *arg)
{
    (void)arg;
    kw_sem_take(&join_gate, KW_FOREVER);
}

static void sleeper_fn(void *arg)
{
    (void)arg;
    kw_thread_sleep(40);
}

static void test_join_states(void)
{
    kw_thread_t *t, *s;
    kw_thread_info_t list[MAX_THREADS + 2];
    uint32_t n, i;
    int found = 0;

    kw_sem_init(&join_gate, 0, 1);
    t = spawn("join-me", join_target, NULL, 9, KW_AFFINITY_ANY);
    s = spawn("sleeper", sleeper_fn, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_thread_state(t) == KW_THREAD_BLOCKED);
    CHECK(kw_thread_state(s) == KW_THREAD_SLEEPING);
    CHECK(kw_thread_state(kw_thread_self()) == KW_THREAD_RUNNING);
    CHECK(kw_thread_join(t, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_thread_join(t, 5) == KW_ETIMEOUT);
    CHECK(kw_thread_join(kw_thread_self(), 5) == KW_EINVAL);

    n = kw_thread_list(list, MAX_THREADS + 2);
    for (i = 0; i < n; i++)
        if (list[i].thread == t) {
            found = 1;
            CHECK(list[i].state == KW_THREAD_BLOCKED);
            CHECK(list[i].prio == 9 && list[i].switches >= 1);
            CHECK(list[i].stack_unused < list[i].stack_size);
        }
    CHECK(found);

    kw_sem_give(&join_gate);
    CHECK(kw_thread_join(t, 2000) == KW_OK);
    CHECK(kw_thread_state(t) == KW_THREAD_DEAD);
    CHECK(kw_thread_join(t, KW_NO_WAIT) == KW_OK);  /* already gone */
    CHECK(kw_thread_join(s, 2000) == KW_OK);
    n = kw_thread_list(list, MAX_THREADS + 2);
    for (i = 0; i < n; i++)
        CHECK(list[i].thread != t && list[i].thread != s);  /* reaped */
}

/* ---- 14. core migration ------------------------------------------------ */
static volatile uint32_t mig_core_seen;
static volatile int mig_bad;

static void self_migrator(void *arg)
{
    uint32_t c, round;
    (void)arg;
    for (round = 0; round < 20; round++)
        for (c = 0; c < NCORES; c++) {
            CHECK(kw_thread_migrate(NULL, c) == KW_OK);
            if (kw_core_id() != c)              /* must already be there */
                mig_bad = 1;
        }
    kw_sem_give(&done);
}

static void mig_spinner(void *arg)
{
    (void)arg;
    while (!stop_flag) {
        (void)kw_tick_get();
        mig_core_seen = kw_core_id();
    }
    kw_sem_give(&done);
}

static void test_migration(void)
{
    kw_thread_t *t;
    kw_thread_info_t info;
    uint32_t c;

    mig_bad = 0;
    t = spawn("mig-self", self_migrator, NULL, 9, KW_AFFINITY_ANY);
    wait_done(1);
    CHECK(mig_bad == 0);
    kw_thread_get_info(t, &info);
    if (NCORES > 1)
        CHECK(info.migrations >= 20u * (NCORES - 1));
    CHECK(kw_thread_migrate(t, NCORES) == KW_EINVAL);
    CHECK(kw_thread_set_affinity(t, 0) == KW_EINVAL);

    /* Move a thread that is busy running on some other core. */
    stop_flag = 0;
    t = spawn("mig-run", mig_spinner, NULL, 14, KW_CORE(0));
    for (c = 0; c < NCORES; c++) {
        CHECK(kw_thread_migrate(t, c) == KW_OK);
        kw_thread_sleep(4);
        CHECK(mig_core_seen == c);
        kw_thread_get_info(t, &info);
        CHECK(info.cpu == c && info.affinity == KW_CORE(c));
    }
    /* A ready thread waiting for a busy core moves to a free one. */
    CHECK(kw_thread_set_affinity(t, KW_AFFINITY_ANY) == KW_OK);
    CHECK(kw_thread_get_affinity(t) ==
          (NCORES == 32 ? 0xFFFFFFFFu : (1u << NCORES) - 1u));
    stop_flag = 1;
    wait_done(1);
}

/* ---- 15. IPI: cross-core calls and core status -------------------------- */
static uint32_t call_cores, call_count;

static void call_fn_record(void *arg)
{
    uint32_t add = (uint32_t)(uintptr_t)arg;
    __atomic_or_fetch(&call_cores, 1u << kw_core_id(), __ATOMIC_SEQ_CST);
    __atomic_add_fetch(&call_count, add, __ATOMIC_SEQ_CST);
}

static void call_storm(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 50; i++)
        CHECK(kw_smp_call(KW_AFFINITY_ANY, call_fn_record,
                          (void *)(uintptr_t)1) == KW_OK);
    kw_sem_give(&done);
}

static void test_ipi_call(void)
{
    uint32_t all = NCORES == 32 ? 0xFFFFFFFFu : (1u << NCORES) - 1u;
    kw_core_info_t ci;
    uint32_t c;

    CHECK(kw_cores_online() == all);
    call_cores = call_count = 0;
    CHECK(kw_smp_call(KW_AFFINITY_ANY, call_fn_record,
                      (void *)(uintptr_t)1) == KW_OK);
    CHECK(call_cores == all && call_count == NCORES);   /* done on return */

    call_cores = call_count = 0;
    CHECK(kw_smp_call(KW_CORE(NCORES - 1), call_fn_record,
                      (void *)(uintptr_t)7) == KW_OK);
    CHECK(call_cores == KW_CORE(NCORES - 1) && call_count == 7);

    /* Concurrent callers from several cores must not deadlock. */
    call_count = 0;
    for (c = 0; c < 4; c++)
        spawn("caller", call_storm, NULL, 12, KW_AFFINITY_ANY);
    wait_done(4);
    CHECK(call_count == 4u * 50u * NCORES);

    for (c = 0; c < NCORES; c++) {
        CHECK(kw_core_get_info(c, &ci) == KW_OK);
        CHECK(ci.online == 1 && ci.switches > 0);
    }
    CHECK(kw_core_get_info(NCORES, &ci) == KW_EINVAL);
}

/* ---- 16. events preempt, from thread and from interrupt ---------------- */
static kw_evt_t pre_evt;
static volatile uint32_t pre_hits;
static uint32_t pre_core;

static void pre_waiter(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 2; i++) {
        kw_evt_wait(&pre_evt, 1, KW_EVT_CLEAR, KW_FOREVER, NULL);
        pre_hits++;
    }
    kw_sem_give(&done);
}

static void pre_isr(void *arg) { (void)arg; kw_evt_set(&pre_evt, 1); }

static void test_event_preempt(void)
{
    uint32_t i;
    pre_core = NCORES - 1;
    kw_evt_init(&pre_evt);
    pre_hits = 0;
    stop_flag = 0;
    spawn("pre-low", low_spinner, NULL, 20, KW_CORE(pre_core));
    spawn("pre-high", pre_waiter, NULL, 3, KW_CORE(pre_core));
    kw_thread_sleep(5);
    for (i = 1; i <= 2; i++) {
        if (i == 1)
            kw_evt_set(&pre_evt, 1);                    /* from a thread */
        else
            kw_sim_isr(pre_core, pre_isr, NULL);        /* from an ISR */
        kw_thread_sleep(3);
        CHECK(pre_hits == i);       /* ran although the spinner never yields */
    }
    stop_flag = 1;
    wait_done(2);
}

/* ---- 17. no ready thread is left behind when events pile up ------------- */
#if KW_CFG_NUM_CORES >= 3
static volatile int hold_x, release_all, a_ran;

static void hold_spinner(void *arg)      /* no kernel calls while held */
{
    (void)arg;
    while (hold_x) { }
    while (!release_all)
        (void)kw_tick_get();
    kw_sem_give(&done);
}

static void busy_spinner(void *arg)
{
    (void)arg;
    while (!release_all)
        (void)kw_tick_get();
    kw_sem_give(&done);
}

static void a_fn(void *arg) { (void)arg; a_ran = 1; kw_sem_give(&done); }

static void b_fn(void *arg)
{
    (void)arg;
    while (!release_all)
        (void)kw_tick_get();
    kw_sem_give(&done);
}

#endif

static void test_no_stranded_thread(void)
{
#if KW_CFG_NUM_CORES >= 3
    uint32_t c;
    int spawned = 0;

    hold_x = 1;
    release_all = 0;
    a_ran = 0;
    kw_thread_set_priority(kw_thread_self(), 1);
    kw_thread_migrate(NULL, 0);                 /* the test owns core 0 */
    spawn("x-low", hold_spinner, NULL, 25, KW_CORE(1)); spawned++;
    spawn("y-mid", busy_spinner, NULL, 20, KW_CORE(2)); spawned++;
    for (c = 3; c < NCORES; c++) {
        spawn("fill", busy_spinner, NULL, 2, KW_CORE(c));
        spawned++;
    }
    kw_thread_sleep(5);
    /* A goes to core 1 (least urgent); core 1 has not switched yet. */
    spawn("A", a_fn, NULL, 10, KW_CORE(1) | KW_CORE(2)); spawned++;
    /* B, more urgent and only allowed on core 1, arrives meanwhile. */
    spawn("B", b_fn, NULL, 5, KW_CORE(1)); spawned++;
    hold_x = 0;
    kw_thread_sleep(10);
    CHECK(a_ran == 1);          /* A must preempt y-mid on core 2 */
    release_all = 1;
    wait_done(spawned);
    kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    kw_thread_set_priority(kw_thread_self(), 10);
#endif
}

/* ---- runner ------------------------------------------------------------ */
static void isr_give(void *arg) { kw_sem_give((kw_sem_t *)arg); }

static void test_isr_wakeup(void)
{
    kw_sem_t s;
    kw_sem_init(&s, 0, 1);
    kw_sim_isr(NCORES - 1, isr_give, &s);       /* give from "interrupt" */
    CHECK(kw_sem_take(&s, 100) == KW_OK);
}

#define RUN(t) do { \
        int f0 = failures; \
        printf("%-28s", #t); \
        fflush(stdout); \
        t(); \
        printf("%s\n", failures == f0 ? "ok" : "FAILED"); \
    } while (0)

static uint32_t runner_stack[1024];
static kw_thread_t runner_thread;

static void runner(void *arg)
{
    (void)arg;
    kw_sem_init(&done, 0, 0);
    RUN(test_sem_timeout);
    RUN(test_isr_wakeup);
    RUN(test_parallel);
    RUN(test_mutex);
    RUN(test_msgq);
    RUN(test_evt);
    RUN(test_priority);
    RUN(test_round_robin);
    RUN(test_priority_inheritance);
    RUN(test_timers);
    RUN(test_affinity);
    RUN(test_framework);
    RUN(test_suspend_resume);
    RUN(test_join_states);
    RUN(test_migration);
    RUN(test_ipi_call);
    RUN(test_event_preempt);
    RUN(test_no_stranded_thread);
    CHECK(kw_thread_stack_unused(&runner_thread) > 0);
    printf("\n%d cores, %d checks, %d failures\n", NCORES, checks, failures);
    fflush(stdout);
    exit(failures ? 1 : 0);
}

int main(void)
{
    alarm(120);                 /* a hang is a failure */
    kw_kernel_init();
    kw_fw_init();
    kw_thread_create(&runner_thread, "runner", runner, NULL, runner_stack,
                     sizeof(runner_stack), 10, KW_AFFINITY_ANY);
    kw_sim_boot(NCORES);
    kw_sim_start_ticker(300);
    for (;;)
        pause();
}
