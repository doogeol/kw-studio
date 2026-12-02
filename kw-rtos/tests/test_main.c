/* kw-rtos host tests. Runs the real kernel on the simulation port. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "kw/kw.h"
#include "kw/kw_fw.h"
#include "kw/kw_work.h"
#include "kw/kw_atomic.h"
#include "kw/kw_module.h"
#include "kw/kw_shell.h"
#include "kw_port.h"

#define NCORES KW_CFG_NUM_CORES
#define STACK_WORDS 256
#define MAX_THREADS 200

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
    /* A must preempt y-mid on core 2. The simulated cores are host threads
     * and the host may be slow to run one, so allow time; a thread that is
     * really stranded never runs, however long we wait. */
    for (c = 0; c < 100 && !a_ran; c++)
        kw_thread_sleep(10);
    CHECK(a_ran == 1);
    release_all = 1;
    wait_done(spawned);
    kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    kw_thread_set_priority(kw_thread_self(), 10);
#endif
}

/* ======================================================================== */
/* Zephyr-style kernel services                                             */
/* ======================================================================== */

/* ---- 18. condition variable: bounded buffer ---------------------------- */
static kw_mutex_t bb_mtx;
static kw_cond_t bb_not_empty, bb_not_full;
static uint32_t bb_buf[4], bb_count, bb_sum;
#define BB_ITEMS 800

static void bb_producer(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 1; i <= BB_ITEMS; i++) {
        kw_mutex_lock(&bb_mtx, KW_FOREVER);
        while (bb_count == 4)
            kw_cond_wait(&bb_not_full, &bb_mtx, KW_FOREVER);
        bb_buf[bb_count++] = i;
        kw_cond_signal(&bb_not_empty);
        kw_mutex_unlock(&bb_mtx);
    }
    kw_sem_give(&done);
}

static void bb_consumer(void *arg)
{
    uint32_t i, sum = 0;
    (void)arg;
    for (i = 0; i < BB_ITEMS; i++) {
        kw_mutex_lock(&bb_mtx, KW_FOREVER);
        while (bb_count == 0)
            kw_cond_wait(&bb_not_empty, &bb_mtx, KW_FOREVER);
        sum += bb_buf[--bb_count];
        kw_cond_broadcast(&bb_not_full);
        kw_mutex_unlock(&bb_mtx);
    }
    __atomic_add_fetch(&bb_sum, sum, __ATOMIC_SEQ_CST);
    kw_sem_give(&done);
}

static void test_condvar(void)
{
    kw_mutex_init(&bb_mtx);
    kw_cond_init(&bb_not_empty);
    kw_cond_init(&bb_not_full);
    bb_count = bb_sum = 0;
    CHECK(kw_cond_wait(&bb_not_empty, &bb_mtx, 5) == KW_EPERM);  /* not owner */
    kw_mutex_lock(&bb_mtx, KW_FOREVER);
    CHECK(kw_cond_wait(&bb_not_empty, &bb_mtx, 5) == KW_ETIMEOUT);
    CHECK(bb_mtx.owner == kw_thread_self());    /* re-acquired */
    kw_mutex_unlock(&bb_mtx);
    spawn("bb-p", bb_producer, NULL, 12, KW_AFFINITY_ANY);
    spawn("bb-p", bb_producer, NULL, 13, KW_AFFINITY_ANY);
    spawn("bb-c", bb_consumer, NULL, 12, KW_AFFINITY_ANY);
    spawn("bb-c", bb_consumer, NULL, 11, KW_AFFINITY_ANY);
    wait_done(4);
    CHECK(bb_sum == 2u * (BB_ITEMS * (BB_ITEMS + 1u) / 2u));
    CHECK(bb_count == 0);
}

/* ---- 19. queue / FIFO / LIFO / stack ----------------------------------- */
typedef struct { void *link; uint32_t v; } qitem_t;
static kw_fifo_t fifo;
static volatile uint32_t fifo_got;

static void fifo_getter(void *arg)
{
    qitem_t *it = (qitem_t *)kw_fifo_get(&fifo, KW_FOREVER);
    (void)arg;
    fifo_got = it ? it->v : 0;
    kw_sem_give(&done);
}

static void fifo_isr_put(void *arg) { kw_fifo_put(&fifo, arg); }

static void test_queue_stack(void)
{
    static qitem_t items[5];
    kw_lifo_t lifo;
    kw_stack_t st;
    uintptr_t sbuf[3], v = 0;
    uint32_t i;

    kw_fifo_init(&fifo);
    kw_lifo_init(&lifo);
    for (i = 0; i < 5; i++)
        items[i].v = i + 1;
    CHECK(kw_fifo_get(&fifo, KW_NO_WAIT) == NULL);
    CHECK(kw_fifo_get(&fifo, 5) == NULL);                   /* timeout */
    for (i = 0; i < 4; i++)
        kw_fifo_put(&fifo, &items[i]);
    CHECK(kw_queue_peek(&fifo) == &items[0]);
    CHECK(kw_queue_remove(&fifo, &items[2]) == KW_OK);
    CHECK(kw_queue_remove(&fifo, &items[2]) == KW_EINVAL);
    CHECK(((qitem_t *)kw_fifo_get(&fifo, KW_NO_WAIT))->v == 1);
    CHECK(((qitem_t *)kw_fifo_get(&fifo, KW_NO_WAIT))->v == 2);
    CHECK(((qitem_t *)kw_fifo_get(&fifo, KW_NO_WAIT))->v == 4);
    CHECK(kw_queue_is_empty(&fifo));
    /* A blocked getter receives an item put from an interrupt. */
    fifo_got = 0;
    spawn("fifo", fifo_getter, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    kw_sim_isr(0, fifo_isr_put, &items[4]);
    wait_done(1);
    CHECK(fifo_got == 5);

    for (i = 0; i < 3; i++)
        kw_lifo_put(&lifo, &items[i]);
    CHECK(((qitem_t *)kw_lifo_get(&lifo, KW_NO_WAIT))->v == 3);
    CHECK(((qitem_t *)kw_lifo_get(&lifo, KW_NO_WAIT))->v == 2);
    CHECK(((qitem_t *)kw_lifo_get(&lifo, KW_NO_WAIT))->v == 1);

    kw_stack_init(&st, sbuf, 3);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_stack_pop(&st, &v, 5) == KW_ETIMEOUT);
    CHECK(kw_stack_push(&st, 10) == KW_OK);
    CHECK(kw_stack_push(&st, 20) == KW_OK);
    CHECK(kw_stack_push(&st, 30) == KW_OK);
    CHECK(kw_stack_push(&st, 40) == KW_ENOMEM);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_OK && v == 30);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_OK && v == 20);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_OK && v == 10);
}

/* ---- 20. pipe: byte stream across threads ------------------------------ */
static kw_pipe_t pipe_obj;
static uint8_t pipe_buf[64];
#define PIPE_TOTAL 20000u
static volatile int pipe_bad;

static void pipe_writer(void *arg)
{
    uint8_t chunk[150];
    uint32_t sent = 0;
    (void)arg;
    while (sent < PIPE_TOTAL) {
        uint32_t n = 1 + (sent * 7u) % sizeof(chunk), i;
        if (n > PIPE_TOTAL - sent)
            n = PIPE_TOTAL - sent;
        for (i = 0; i < n; i++)
            chunk[i] = (uint8_t)((sent + i) * 31u);
        if (kw_pipe_write(&pipe_obj, chunk, n, KW_FOREVER) != (int)n)
            pipe_bad = 1;
        sent += n;
    }
    kw_sem_give(&done);
}

static void pipe_reader(void *arg)
{
    uint8_t chunk[37];
    uint32_t got = 0;
    (void)arg;
    while (got < PIPE_TOTAL) {
        int n = kw_pipe_read(&pipe_obj, chunk, sizeof(chunk), KW_FOREVER), i;
        if (n <= 0) {
            pipe_bad = 1;
            break;
        }
        for (i = 0; i < n; i++)
            if (chunk[i] != (uint8_t)((got + (uint32_t)i) * 31u))
                pipe_bad = 1;
        got += (uint32_t)n;
    }
    kw_sem_give(&done);
}

static void test_pipe(void)
{
    uint8_t tmp[100] = { 0 };
    kw_pipe_init(&pipe_obj, pipe_buf, sizeof(pipe_buf));
    pipe_bad = 0;
    CHECK(kw_pipe_read(&pipe_obj, tmp, 10, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_pipe_read(&pipe_obj, tmp, 10, 5) == KW_ETIMEOUT);
    CHECK(kw_pipe_write(&pipe_obj, tmp, 100, KW_NO_WAIT) == 64);  /* partial */
    CHECK(kw_pipe_write(&pipe_obj, tmp, 10, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_pipe_write(&pipe_obj, tmp, 10, 5) == KW_ETIMEOUT);
    CHECK(kw_pipe_read(&pipe_obj, tmp, 100, KW_NO_WAIT) == 64);
    spawn("pipe-w", pipe_writer, NULL, 12, KW_AFFINITY_ANY);
    spawn("pipe-r", pipe_reader, NULL, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(pipe_bad == 0);
    CHECK(pipe_obj.count == 0);
}

/* ---- 21. mailbox ------------------------------------------------------- */
static kw_mbox_t mbox;
static kw_thread_t *mb_rx_a, *mb_rx_b;
static char mb_text_a[16], mb_text_b[16];
static uint32_t mb_info_a, mb_size_a;
static kw_thread_t *mb_from_a;

static void mb_receiver_a(void *arg)
{
    kw_mbox_msg_t m = { mb_text_a, 4, 0, NULL };    /* small buffer: truncates */
    (void)arg;
    CHECK(kw_mbox_get(&mbox, &m, KW_FOREVER) == KW_OK);
    mb_info_a = m.info;
    mb_size_a = m.size;
    mb_from_a = m.peer;
    kw_sem_give(&done);
}

static void mb_receiver_b(void *arg)
{
    kw_mbox_msg_t m = { mb_text_b, sizeof(mb_text_b), 0, NULL };
    (void)arg;
    CHECK(kw_mbox_get(&mbox, &m, KW_FOREVER) == KW_OK);
    kw_sem_give(&done);
}

static void test_mailbox(void)
{
    kw_mbox_msg_t m;
    char nothing[4];

    kw_mbox_init(&mbox);
    m.data = nothing; m.size = 4; m.info = 0; m.peer = NULL;
    CHECK(kw_mbox_get(&mbox, &m, KW_NO_WAIT) == KW_EAGAIN);
    m.size = 4;
    CHECK(kw_mbox_put(&mbox, &m, 5) == KW_ETIMEOUT);    /* nobody receiving */

    mb_rx_a = spawn("mb-a", mb_receiver_a, NULL, 9, KW_AFFINITY_ANY);
    mb_rx_b = spawn("mb-b", mb_receiver_b, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    /* Addressed to B although A waits first. */
    m.data = "to-b"; m.size = 5; m.info = 22; m.peer = mb_rx_b;
    CHECK(kw_mbox_put(&mbox, &m, 100) == KW_OK);
    wait_done(1);
    CHECK(mb_text_b[0] == 't' && mb_text_b[3] == 'b' && mb_text_a[0] == 0);
    m.data = "hello-a"; m.size = 8; m.info = 11; m.peer = NULL;
    CHECK(kw_mbox_put(&mbox, &m, 100) == KW_OK);
    CHECK(m.size == 4);                                 /* receiver took 4 */
    wait_done(1);
    CHECK(mb_info_a == 11 && mb_size_a == 4 && mb_text_a[0] == 'h');
    CHECK(mb_from_a == kw_thread_self());
}

/* ---- 22. poll ---------------------------------------------------------- */
static kw_sem_t p_sem;
static kw_msgq_t p_mq;
static uint32_t p_mq_buf[2];
static kw_queue_t p_q;
static kw_evt_t p_evt;
static kw_poll_signal_t p_sig;
static volatile uint32_t poll_seen;
static volatile int poll_rounds;

static void poller(void *arg)
{
    kw_poll_event_t ev[5];
    uint32_t v;
    (void)arg;
    kw_poll_event_init(&ev[0], KW_POLL_SEM, &p_sem, 0);
    kw_poll_event_init(&ev[1], KW_POLL_MSGQ, &p_mq, 0);
    kw_poll_event_init(&ev[2], KW_POLL_QUEUE, &p_q, 0);
    kw_poll_event_init(&ev[3], KW_POLL_EVT, &p_evt, 0x4);
    kw_poll_event_init(&ev[4], KW_POLL_SIGNAL, &p_sig, 0);
    for (;;) {
        if (kw_poll(ev, 5, KW_FOREVER) != KW_OK)
            break;
        if (ev[0].ready && kw_sem_take(&p_sem, KW_NO_WAIT) == KW_OK)
            poll_seen |= 1;
        if (ev[1].ready && kw_msgq_recv(&p_mq, &v, KW_NO_WAIT) == KW_OK)
            poll_seen |= 2;
        if (ev[2].ready && kw_queue_get(&p_q, KW_NO_WAIT))
            poll_seen |= 4;
        if (ev[3].ready) {
            kw_evt_clear(&p_evt, 0x4);
            poll_seen |= 8;
        }
        poll_rounds++;
        if (ev[4].ready)
            break;
    }
    poll_seen |= 16;
    kw_sem_give(&done);
}

static void test_poll(void)
{
    static qitem_t item;
    kw_poll_event_t ev[2];
    uint32_t v = 5;

    kw_sem_init(&p_sem, 0, 10);
    kw_msgq_init(&p_mq, p_mq_buf, sizeof(p_mq_buf[0]), 2);
    kw_queue_init(&p_q);
    kw_evt_init(&p_evt);
    kw_poll_signal_init(&p_sig);
    poll_seen = 0;
    poll_rounds = 0;

    kw_poll_event_init(&ev[0], KW_POLL_SEM, &p_sem, 0);
    kw_poll_event_init(&ev[1], KW_POLL_MSGQ, &p_mq, 0);
    CHECK(kw_poll(ev, 2, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_poll(ev, 2, 5) == KW_ETIMEOUT);
    kw_sem_give(&p_sem);
    CHECK(kw_poll(ev, 2, 5) == KW_OK && ev[0].ready && !ev[1].ready);
    kw_sem_take(&p_sem, KW_NO_WAIT);

    spawn("poller", poller, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(poll_seen == 0);
    kw_sem_give(&p_sem);            kw_thread_sleep(3); CHECK(poll_seen == 1);
    kw_msgq_send(&p_mq, &v, 0);     kw_thread_sleep(3); CHECK(poll_seen == 3);
    kw_queue_append(&p_q, &item);   kw_thread_sleep(3); CHECK(poll_seen == 7);
    kw_evt_set(&p_evt, 0x3);        kw_thread_sleep(3); CHECK(poll_seen == 7);  /* other bits */
    kw_evt_set(&p_evt, 0x4);        kw_thread_sleep(3); CHECK(poll_seen == 15);
    CHECK(poll_rounds == 4);        /* no spurious wake-ups */
    kw_poll_signal_raise(&p_sig, 7);
    wait_done(1);
    CHECK(poll_seen == 31 && p_sig.result == 7);
    kw_poll_signal_reset(&p_sig);
    CHECK(p_sig.signaled == 0);
}

/* ---- 23. heap ---------------------------------------------------------- */
static kw_heap_t heap;
static uint8_t heap_mem[4096] __attribute__((aligned(8)));
static volatile int heap_bad;
static volatile void *heap_late;

static void heap_stress(void *arg)
{
    uint32_t seed = (uint32_t)(uintptr_t)arg, i, j;
    void *held[6] = { 0 };
    uint32_t sizes[6] = { 0 };
    for (i = 0; i < 1500; i++) {
        uint32_t k = (seed = seed * 1103515245u + 12345u) >> 16;
        uint32_t slot = k % 6;
        if (held[slot]) {
            uint8_t *p = (uint8_t *)held[slot];
            for (j = 0; j < sizes[slot]; j++)
                if (p[j] != (uint8_t)(slot + seed * 0 + (uintptr_t)arg))
                    heap_bad = 1;
            kw_heap_free(&heap, held[slot]);
            held[slot] = NULL;
        } else {
            sizes[slot] = 1 + (k >> 3) % 120;
            held[slot] = kw_heap_alloc(&heap, sizes[slot], 2000);
            if (!held[slot]) {
                heap_bad = 1;
                continue;
            }
            if ((uintptr_t)held[slot] & 7u)
                heap_bad = 1;
            for (j = 0; j < sizes[slot]; j++)
                ((uint8_t *)held[slot])[j] = (uint8_t)(slot + (uintptr_t)arg);
        }
    }
    for (i = 0; i < 6; i++)
        kw_heap_free(&heap, held[i]);
    kw_sem_give(&done);
}

static void heap_waiter(void *arg)
{
    (void)arg;
    heap_late = kw_heap_alloc(&heap, 3000, KW_FOREVER);  /* blocks until freed */
    kw_sem_give(&done);
}

static void test_heap(void)
{
    void *a, *b, *c;
    uint32_t total;

    CHECK(kw_heap_init(&heap, heap_mem, sizeof(heap_mem)) == KW_OK);
    total = heap.free_bytes;
    heap_bad = 0;
    a = kw_heap_alloc(&heap, 1000, KW_NO_WAIT);
    b = kw_heap_alloc(&heap, 1000, KW_NO_WAIT);
    c = kw_heap_alloc(&heap, 1000, KW_NO_WAIT);
    CHECK(a && b && c && a != b && b != c);
    CHECK(kw_heap_alloc(&heap, 2000, KW_NO_WAIT) == NULL);
    CHECK(kw_heap_alloc(&heap, 2000, 5) == NULL);           /* timeout */
    kw_heap_free(&heap, b);
    CHECK(kw_heap_alloc(&heap, 1500, KW_NO_WAIT) == NULL);  /* fragmented */
    heap_late = NULL;
    spawn("heap-w", heap_waiter, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(heap_late == NULL);
    kw_heap_free(&heap, a);
    kw_thread_sleep(3);
    CHECK(heap_late == NULL);       /* still not enough in one piece */
    kw_heap_free(&heap, c);         /* coalesces into one block */
    wait_done(1);
    CHECK(heap_late != NULL);
    kw_heap_free(&heap, (void *)heap_late);
    CHECK(heap.free_bytes == total);

    spawn("heap-s", heap_stress, (void *)(uintptr_t)1, 12, KW_AFFINITY_ANY);
    spawn("heap-s", heap_stress, (void *)(uintptr_t)2, 12, KW_AFFINITY_ANY);
    spawn("heap-s", heap_stress, (void *)(uintptr_t)3, 13, KW_AFFINITY_ANY);
    wait_done(3);
    CHECK(heap_bad == 0);
    CHECK(heap.free_bytes == total);
    a = kw_heap_alloc(&heap, total - 16, KW_NO_WAIT);       /* fully merged */
    CHECK(a != NULL);
    kw_heap_free(&heap, a);
}

/* ---- 24. work queues --------------------------------------------------- */
typedef struct { kw_work_t work; uint32_t runs; } cwork_t;
static kw_workq_t wq;
static uint32_t wq_stack[STACK_WORDS];
static cwork_t cw[8], slow_work, self_work;
static kw_dwork_t dwork;
static volatile uint32_t dwork_runs;
static volatile kw_tick_t dwork_at;
static kw_sem_t slow_gate;

static void cw_fn(kw_work_t *w) { ((cwork_t *)w)->runs++; }
static void slow_fn(kw_work_t *w) { ((cwork_t *)w)->runs++; kw_sem_take(&slow_gate, KW_FOREVER); }
static void self_fn(kw_work_t *w)
{
    if (++((cwork_t *)w)->runs < 5)
        kw_work_submit(&wq, w);                 /* resubmit from the handler */
}
static void dwork_fn(kw_work_t *w) { (void)w; dwork_at = kw_tick_get(); dwork_runs++; }
static void isr_submit(void *arg) { kw_work_submit(&wq, (kw_work_t *)arg); }

static void test_workq(void)
{
    static int started;
    uint32_t i;
    kw_tick_t t0;

    if (!started) {
        started = 1;
        CHECK(kw_workq_start(&wq, "wq", wq_stack, sizeof(wq_stack), 7,
                             KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_sys_workq_start() == KW_OK);
    }
    kw_sem_init(&slow_gate, 0, 1);
    for (i = 0; i < 8; i++) {
        kw_work_init(&cw[i].work, cw_fn);
        cw[i].runs = 0;
    }
    kw_work_init(&slow_work.work, slow_fn);  slow_work.runs = 0;
    kw_work_init(&self_work.work, self_fn);  self_work.runs = 0;

    /* Submitted from interrupts, run in the worker thread. */
    for (i = 0; i < 8; i++)
        kw_sim_isr(i % NCORES, isr_submit, &cw[i].work);
    CHECK(kw_workq_flush(&wq, 2000) == KW_OK);
    for (i = 0; i < 8; i++)
        CHECK(cw[i].runs == 1);

    /* While the worker is busy: double submit runs once, cancel removes. */
    kw_work_submit(&wq, &slow_work.work);
    kw_thread_sleep(3);
    CHECK(kw_work_submit(&wq, &cw[0].work) == 1);
    CHECK(kw_work_submit(&wq, &cw[0].work) == 0);
    CHECK(kw_work_submit(&wq, &cw[1].work) == 1);
    CHECK(kw_work_cancel(&wq, &cw[1].work) == 1);
    CHECK(kw_work_cancel(&wq, &cw[1].work) == 0);
    kw_sem_give(&slow_gate);
    CHECK(kw_workq_flush(&wq, 2000) == KW_OK);
    CHECK(cw[0].runs == 2 && cw[1].runs == 1 && slow_work.runs == 1);

    kw_work_submit(&wq, &self_work.work);
    kw_thread_sleep(5);
    CHECK(self_work.runs == 5);

    /* Delayed work on the system work queue. */
    kw_dwork_init(&dwork, dwork_fn);
    dwork_runs = 0;
    t0 = kw_tick_get();
    kw_dwork_schedule(&kw_sys_workq, &dwork, 15);
    kw_thread_sleep(5);
    CHECK(dwork_runs == 0);
    kw_thread_sleep(20);
    CHECK(dwork_runs == 1 && dwork_at >= t0 + 15);
    kw_dwork_schedule(&kw_sys_workq, &dwork, 15);
    kw_dwork_cancel(&dwork);
    kw_thread_sleep(25);
    CHECK(dwork_runs == 1);                     /* cancelled in time */
}

/* ---- 25. scheduler lock ------------------------------------------------ */
static kw_sem_t sl_go, sl_locked;
static volatile int sl_high_ran, sl_ok;

static void sl_high(void *arg)
{
    (void)arg;
    kw_sem_take(&sl_go, KW_FOREVER);
    sl_high_ran = 1;
    kw_sem_give(&done);
}

static void sl_low(void *arg)
{
    kw_tick_t end;
    (void)arg;
    kw_sched_lock();
    kw_sched_lock();                            /* nests */
    kw_sem_give(&sl_locked);
    end = kw_tick_get() + 15;
    while (kw_tick_get() < end) { }
    sl_ok = (sl_high_ran == 0);                 /* not preempted while locked */
    kw_sched_unlock();
    sl_ok = sl_ok && (sl_high_ran == 0);
    kw_sched_unlock();                          /* preempted right here */
    sl_ok = sl_ok && (sl_high_ran == 1);
    kw_sem_give(&done);
}

static void test_sched_lock(void)
{
    uint32_t core = NCORES - 1;
    kw_sem_init(&sl_go, 0, 1);
    kw_sem_init(&sl_locked, 0, 1);
    sl_high_ran = sl_ok = 0;
    spawn("sl-high", sl_high, NULL, 3, KW_CORE(core));
    spawn("sl-low", sl_low, NULL, 20, KW_CORE(core));
    CHECK(kw_sem_take(&sl_locked, 2000) == KW_OK);
    kw_sem_give(&sl_go);                        /* high is ready, low holds the lock */
    wait_done(2);
    CHECK(sl_ok == 1);
}

/* ---- 26. abort, wakeup, thread data ------------------------------------ */
static kw_sem_t never;
static volatile int ab_reached;

static void ab_blocked(void *arg) { (void)arg; kw_sem_take(&never, KW_FOREVER); ab_reached = 1; }
static void ab_poller(void *arg)
{
    kw_poll_event_t ev;
    (void)arg;
    kw_poll_event_init(&ev, KW_POLL_SEM, &never, 0);
    kw_poll(&ev, 1, KW_FOREVER);
    ab_reached = 1;
}
static void ab_spinner(void *arg)
{
    (void)arg;
    for (;;)
        (void)kw_tick_get();
}
static void ab_sleeper(void *arg)
{
    kw_tick_t t0 = kw_tick_get();
    (void)arg;
    kw_thread_sleep(100000);
    ab_reached = (kw_tick_get() - t0 < 1000) ? 2 : 3;
    kw_sem_give(&done);
}

static void test_abort_wakeup(void)
{
    kw_thread_t *b, *p, *s, *r, *z;
    int tag = 42;

    kw_sem_init(&never, 0, 1);
    ab_reached = 0;
    b = spawn("ab-blk", ab_blocked, NULL, 9, KW_AFFINITY_ANY);
    p = spawn("ab-poll", ab_poller, NULL, 9, KW_AFFINITY_ANY);
    s = spawn("ab-spin", ab_spinner, NULL, 14, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    r = spawn("ab-ready", ab_spinner, NULL, 31 < KW_PRIO_LOWEST ? 31 : KW_PRIO_LOWEST,
              KW_CORE(0));
    CHECK(kw_thread_abort(b) == KW_OK);
    CHECK(kw_thread_abort(p) == KW_OK);
    CHECK(kw_thread_abort(s) == KW_OK);
    CHECK(kw_thread_abort(r) == KW_OK);
    CHECK(kw_thread_join(b, 2000) == KW_OK);
    CHECK(kw_thread_join(p, 2000) == KW_OK);
    CHECK(kw_thread_join(s, 2000) == KW_OK);
    CHECK(kw_thread_join(r, 2000) == KW_OK);
    CHECK(kw_thread_state(s) == KW_THREAD_DEAD);
    CHECK(kw_thread_abort(s) == KW_OK);         /* already dead */
    kw_sem_give(&never);                        /* nobody left to take it */
    kw_thread_sleep(3);
    CHECK(ab_reached == 0 && never.count == 1);

    z = spawn("ab-sleep", ab_sleeper, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_thread_wakeup(z) == KW_OK);
    wait_done(1);
    CHECK(ab_reached == 2);                     /* woke long before 100000 ticks */

    kw_thread_set_data(kw_thread_self(), &tag);
    CHECK(kw_thread_get_data(kw_thread_self()) == &tag);
}

/* ---- 27. timers, time, misc -------------------------------------------- */
static kw_spinlock_t spin;
static volatile uint32_t spin_counter;
static kw_atomic_t atom;

static void spin_worker(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 20000; i++) {
        uint32_t key = kw_spin_lock(&spin);
        spin_counter = spin_counter + 1;
        kw_spin_unlock(&spin, key);
        kw_atomic_inc(&atom);
    }
    kw_sem_give(&done);
}

static kw_ring_t ring;
static uint8_t ring_buf[32];
static volatile int ring_bad;
#define RING_TOTAL 30000u

static void ring_producer(void *arg)
{
    uint32_t sent = 0;
    (void)arg;
    while (sent < RING_TOTAL) {
        uint8_t b[5];
        uint32_t i, n;
        for (i = 0; i < 5; i++)
            b[i] = (uint8_t)(sent + i);
        n = kw_ring_put(&ring, b, RING_TOTAL - sent < 5 ? RING_TOTAL - sent : 5);
        sent += n;
        if (!n)
            kw_thread_yield();
    }
    kw_sem_give(&done);
}

static void ring_consumer(void *arg)
{
    uint32_t got = 0;
    (void)arg;
    while (got < RING_TOTAL) {
        uint8_t b[7];
        uint32_t n = kw_ring_get(&ring, b, 7), i;
        for (i = 0; i < n; i++)
            if (b[i] != (uint8_t)(got + i))
                ring_bad = 1;
        got += n;
        if (!n)
            kw_thread_yield();
    }
    kw_sem_give(&done);
}

static void long_sleeper(void *arg)
{
    (void)arg;
    kw_thread_sleep(50000);
    kw_sem_give(&done);
}

static void test_timer_time_misc(void)
{
    kw_timer_t t;
    kw_msgq_t q;
    uint32_t qb[3], v = 1, key;
    kw_tick_t t0;
    kw_atomic_t bits[2] = { 0, 0 };
    int i;

    /* Timer used as a periodic wait, no callback. */
    kw_timer_init(&t, NULL, NULL);
    CHECK(kw_timer_status_sync(&t) == 0);       /* not running: no wait */
    kw_timer_start(&t, 5, 5);
    t0 = kw_tick_get();
    CHECK(kw_timer_status_sync(&t) >= 1);
    CHECK(kw_tick_get() - t0 >= 4);
    kw_thread_sleep(12);
    CHECK(kw_timer_status_get(&t) >= 2);
    kw_timer_stop(&t);

    /* Tickless support: jump time forward to the next timeout. */
    spawn("long", long_sleeper, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_tick_next_timeout() <= 50000);
    t0 = kw_tick_get();
    kw_tick_advance(50000);
    wait_done(1);
    CHECK(kw_tick_get() - t0 >= 50000);
    CHECK(kw_uptime_ms() == kw_tick_get() * 1000u / KW_CFG_TICK_HZ ||
          kw_uptime_ms() > 0);

    /* Message queue peek and purge. */
    kw_msgq_init(&q, qb, sizeof(qb[0]), 3);
    CHECK(kw_msgq_peek(&q, &v) == KW_EAGAIN);
    v = 77; kw_msgq_send(&q, &v, KW_NO_WAIT);
    v = 88; kw_msgq_send(&q, &v, KW_NO_WAIT);
    v = 0;
    CHECK(kw_msgq_peek(&q, &v) == KW_OK && v == 77 && kw_msgq_count(&q) == 2);
    kw_msgq_purge(&q);
    CHECK(kw_msgq_count(&q) == 0);

    /* Spinlock and atomics across cores. */
    spin.locked = 0;
    spin_counter = 0;
    kw_atomic_set(&atom, 0);
    for (i = 0; i < 4; i++)
        spawn("spin", spin_worker, NULL, 12, KW_AFFINITY_ANY);
    wait_done(4);
    CHECK(spin_counter == 80000 && kw_atomic_get(&atom) == 80000);
    CHECK(kw_atomic_cas(&atom, 80000, 5) == 1 && kw_atomic_cas(&atom, 80000, 6) == 0);
    CHECK(kw_atomic_test_and_set_bit(bits, 40) == 0);
    CHECK(kw_atomic_test_bit(bits, 40) == 1 && bits[1] == (1u << 8));
    CHECK(kw_atomic_test_and_clear_bit(bits, 40) == 1 && bits[1] == 0);

    key = kw_irq_lock();
    CHECK(kw_is_in_isr() == 0);
    kw_irq_unlock(key);
    kw_busy_wait(200);

    /* Lock-free ring between two threads. */
    CHECK(kw_ring_init(&ring, ring_buf, 30) == KW_EINVAL);  /* not a power of 2 */
    CHECK(kw_ring_init(&ring, ring_buf, sizeof(ring_buf)) == KW_OK);
    ring_bad = 0;
    spawn("ring-p", ring_producer, NULL, 12, KW_AFFINITY_ANY);
    spawn("ring-c", ring_consumer, NULL, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(ring_bad == 0 && kw_ring_used(&ring) == 0);
}

/* ---- 28. module loader: validation (host cannot execute ARM modules) --- */
static uint32_t crc32_ref(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        int k;
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void test_module_validation(void)
{
    static uint8_t arena[4096] __attribute__((aligned(8)));
    static uint8_t file[32 + 64 + 4];
    kw_mod_header_t h = { KW_MOD_MAGIC, 0x1234, 64, 16, 1, 0, sizeof(file), 0 };
    kw_mod_status_t st[2];
    kw_mod_loader_t ld;
    uint32_t free0, i;

    CHECK(kw_mod_init(arena, sizeof(arena), 0x1234) == KW_OK);
    free0 = kw_mod_free_bytes();
    memset(file, 0, sizeof(file));
    memcpy(file + 32, "fake", 5);
    memcpy(file, &h, 32);
    h.crc32 = crc32_ref(file, sizeof(file));
    memcpy(file, &h, 32);

    /* Well-formed container, but there is no ARM code to run here. */
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_ENOEXEC);
    CHECK(kw_mod_load(file, sizeof(file) - 1, NULL) == KW_ENOEXEC);  /* truncated */
    CHECK(kw_mod_load(file, 10, NULL) == KW_ENOEXEC);
    file[40] ^= 1;
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_ENOEXEC);      /* bad CRC */
    file[40] ^= 1;
    file[4] ^= 1;
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_EVERSION);     /* other kernel */
    file[4] ^= 1;
    file[0] ^= 1;
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_ENOEXEC);      /* bad magic */
    file[0] ^= 1;
    kw_mod_load_begin(&ld);
    for (i = 0; i < sizeof(file); i++)
        (void)kw_mod_load_write(&ld, &file[i], 1);
    CHECK(ld.got == sizeof(file) && ld.error == KW_OK);              /* streamed fully */
    CHECK(kw_mod_load_end(&ld, 0, NULL) == KW_EINVAL);               /* abandoned */
    CHECK(kw_mod_free_bytes() == free0);                             /* nothing leaked */
    CHECK(kw_mod_list(st, 2) == 0);
    CHECK(kw_mod_unload("nope") == KW_EINVAL);
}

/* ---- 29. shell --------------------------------------------------------- */
static kw_shell_t shell;
static uint32_t shell_stack[1024];
static kw_pipe_t sh_in;
static uint8_t sh_in_buf[128];
static char sh_out[8192];
static volatile uint32_t sh_out_len;

static int sh_getc(void *ctx, uint32_t timeout)
{
    uint8_t c;
    (void)ctx;
    return kw_pipe_read(&sh_in, &c, 1, timeout) == 1 ? c : -1;
}

static void sh_putc(void *ctx, char c)
{
    (void)ctx;
    if (sh_out_len < sizeof(sh_out) - 1)
        sh_out[sh_out_len++] = c;
}

/* Type a line at the shell and return what it printed. */
static const char *sh_type(const char *text)
{
    sh_out_len = 0;
    kw_pipe_write(&sh_in, text, (uint32_t)strlen(text), KW_FOREVER);
    kw_thread_sleep(8);
    sh_out[sh_out_len] = 0;
    return sh_out;
}

static int my_cmd(kw_shell_t *sh, int argc, char **argv)
{
    kw_shell_printf(sh, "[%d|%s|%5d|%-5u|%04x|%c|%%]\n", argc, argv[argc - 1],
                    -42, 7u, 0xabu, 'z');
    return KW_OK;
}

static void sh_victim(void *arg)
{
    (void)arg;
    for (;;)
        kw_thread_sleep(1000);
}

static void test_shell(void)
{
    static uint8_t arena[2048] __attribute__((aligned(8)));
    static kw_shell_cmd_t extra = { "mine", "test command", my_cmd, NULL };
    kw_shell_io_t io = { sh_getc, sh_putc, NULL };
    kw_thread_t *v;
    const char *o;

    kw_mod_init(arena, sizeof(arena), 0x1234);
    kw_pipe_init(&sh_in, sh_in_buf, sizeof(sh_in_buf));
    kw_shell_init(&shell, &io);
    CHECK(kw_shell_start(&shell, shell_stack, sizeof(shell_stack), 6) == KW_OK);
    v = spawn("victim", sh_victim, NULL, 15, KW_CORE(0));
    kw_thread_sleep(3);

    o = sh_type("help\r");
    CHECK(strstr(o, "ps") && strstr(o, "insmod") && strstr(o, "taskset") && strstr(o, "kw> "));
    o = sh_type("ps\r\n");                                  /* CR LF = one line */
    CHECK(strstr(o, "victim") && strstr(o, "sleeping") && strstr(o, "runner") && strstr(o, "shell"));
    CHECK(strstr(strstr(o, "kw> ") + 1, "kw> ") == NULL);   /* exactly one prompt */
    o = sh_type("cores\n");
    CHECK(strstr(o, "online") && !strstr(o, "offline"));
    o = sh_type("uptime\n");
    CHECK(strstr(o, " ticks)"));
    o = sh_type("echo  one   two\n");
    CHECK(strstr(o, "\r\none two\r\n"));
    o = sh_type("nosuch\n");
    CHECK(strstr(o, "command not found"));
    o = sh_type("ecx\b\bcho fixed\n");                       /* backspace editing */
    CHECK(strstr(o, "\r\nfixed\r\n"));
    o = sh_type("garbage\x03" "echo clean\n");              /* Ctrl-C drops the line */
    CHECK(strstr(o, "\r\nclean\r\n") && !strstr(o, "not found"));
    o = sh_type("\x1b[A\n");                                /* up arrow: last command */
    CHECK(strstr(o, "\r\nclean\r\n"));
    o = sh_type("\x1b[A\x1b[A\x1b[B\n");                    /* up, up, down */
    CHECK(strstr(o, "\r\nclean\r\n"));
    o = sh_type("a b c d e f g h i\n");
    CHECK(strstr(o, "too many arguments"));

    /* Thread control from the shell. */
    o = sh_type("suspend victim\n");
    CHECK(strstr(o, "ok"));
    kw_thread_sleep(3);
    CHECK(kw_thread_get_info(v, &shell.threads[0]) == KW_OK && v->suspend_req);
    o = sh_type("resume victim\n");
    CHECK(strstr(o, "ok") && !v->suspend_req);
    o = sh_type("prio victim 9\n");
    CHECK(strstr(o, "ok") && v->base_prio == 9);
    o = sh_type("taskset victim 0x1\n");
    CHECK(strstr(o, "ok") && kw_thread_get_affinity(v) == 1);
    o = sh_type("taskset victim 0\n");
    CHECK(strstr(o, "error: invalid argument"));
    o = sh_type("prio victim\n");
    CHECK(strstr(o, "usage: prio"));
    o = sh_type("kill nobody\n");
    CHECK(strstr(o, "no such thread: nobody"));
    {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "kill %08x\n", (unsigned)(uintptr_t)v);  /* by ps ID */
        o = sh_type(cmd);
        CHECK(strstr(o, "ok"));
    }
    CHECK(kw_thread_join(v, 2000) == KW_OK);
    o = sh_type("ps\n");
    CHECK(!strstr(o, "victim"));
    o = sh_type("kill 12345678\n");                         /* stale / made-up ID */
    CHECK(strstr(o, "no such thread"));

    /* Registered commands. */
    CHECK(kw_shell_register(&extra) == KW_OK);
    o = sh_type("mine x y\n");
    CHECK(strstr(o, "[3|y|  -42|7    |00ab|z|%]"));
    o = sh_type("help\n");
    CHECK(strstr(o, "mine") && strstr(o, "test command"));
    CHECK(kw_shell_unregister(&extra) == KW_OK);
    CHECK(kw_shell_unregister(&extra) == KW_EINVAL);
    o = sh_type("mine\n");
    CHECK(strstr(o, "command not found"));

    /* Modules: the image is sent after the command, as raw bytes. */
    o = sh_type("lsmod\n");
    CHECK(strstr(o, "bytes free for modules"));
    o = sh_type("rmmod nothing\n");
    CHECK(strstr(o, "error: invalid argument"));
    o = sh_type("insmod 5\n");
    CHECK(strstr(o, "usage: insmod"));
    o = sh_type("insmod 40\n");
    CHECK(strstr(o, "send 40 bytes") && !strstr(o, "kw> "));    /* waiting for data */
    o = sh_type("help\nhelp\nhelp\nhelp\nhelp\nhelp\nhelp\nhelp\n");  /* 40 bytes of "file" */
    CHECK(strstr(o, "error: not a valid module") && strstr(o, "kw> ") && !strstr(o, "taskset"));
    o = sh_type("echo back\n");
    CHECK(strstr(o, "\r\nback\r\n"));                       /* command mode again */
    o = sh_type("insmod 64\n");
    CHECK(strstr(o, "send 64 bytes"));
    sh_out_len = 0;
    kw_tick_advance(KW_MS(3000) + 5);                       /* the sender goes silent */
    kw_thread_sleep(5);
    sh_out[sh_out_len] = 0;
    CHECK(strstr(sh_out, "transfer timed out"));
    o = sh_type("echo alive\n");
    CHECK(strstr(o, "\r\nalive\r\n"));
    CHECK(kw_thread_abort(&shell.thread) == KW_OK && kw_thread_join(&shell.thread, 2000) == KW_OK);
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

void test_fs_all(int *checks_out, int *failures_out);
void test_sched_all(int *checks_out, int *failures_out);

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
    RUN(test_condvar);
    RUN(test_queue_stack);
    RUN(test_pipe);
    RUN(test_mailbox);
    RUN(test_poll);
    RUN(test_heap);
    RUN(test_workq);
    RUN(test_sched_lock);
    RUN(test_abort_wakeup);
    RUN(test_timer_time_misc);
    RUN(test_module_validation);
    RUN(test_shell);
    test_fs_all(&checks, &failures);
    test_sched_all(&checks, &failures);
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
