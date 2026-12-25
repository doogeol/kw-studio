/* kw-rtos host tests: event framework, work queues. */
#include "kw_test_pool.h"
#include <kw/kw_fw.h>
#include <kw/kw_work.h>
#include <kw/kw_arch.h>

/* ---- 11. event framework ----------------------------------------------- */
enum { SIG_PING = KW_SIG_USER, SIG_PONG, SIG_NEWS, SIG_TICK, SIG_SHARED };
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

/* Pooled events with two receivers: the publisher counts references up while the actors count them down on other cores.
 * A lost count keeps a block for ever or frees it while somebody still reads it. */
static void test_shared_events(void)
{
    void *all[17];
    uint32_t i, n = 0, posted = 0, tries = 0;

    CHECK(kw_subscribe(&ping_ao.super, SIG_SHARED) == KW_OK && kw_subscribe(&pong_ao.super, SIG_SHARED) == KW_OK);
    while (posted < 20000u && ++tries < 2000000u) {
        ball_evt_t *b = (ball_evt_t *)kw_event_new(sizeof(*b), SIG_SHARED);
        if (!b) {
            kw_thread_yield();
            continue;
        }
        b->seq = posted++;
        (void)kw_publish(&b->super);            /* dropped for an actor whose queue is full */
    }
    CHECK(posted == 20000u);
    CHECK(kw_unsubscribe(&ping_ao.super, SIG_SHARED) == KW_OK && kw_unsubscribe(&pong_ao.super, SIG_SHARED) == KW_OK);
    kw_thread_sleep(20);
    for (i = 0; i < 17u; i++) {
        all[i] = kw_event_new(sizeof(ball_evt_t), SIG_SHARED);
        n += all[i] != NULL;
    }
    CHECK(n == 16u && !all[16]);
    for (i = 0; i < 16u; i++)
        kw_event_gc((kw_event_t *)all[i]);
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
        CHECK(kw_sys_workq.thread.base_prio == KW_PRIO_LOWEST - 1);     /* KW_CFG_SYS_WORKQ_PRIO 255 */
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

/* ---- cancel ---------------------------------------------------------------- */
/* The worker is less urgent than the runner and on its core: it waits for work, gets ready, and does not run before the
 * runner waits. */
static kw_workq_t late_wq;
static uint32_t late_stack[STACK_WORDS];
static struct { kw_dwork_t dw; } back;           /* memory that is used for something else after a cancel */
static uint32_t back_runs;

static void back_fn(kw_work_t *w) { (void)w; (void)__atomic_add_fetch(&back_runs, 1, __ATOMIC_RELAXED); }
static uint32_t runs_now(void) { return __atomic_load_n(&back_runs, __ATOMIC_RELAXED); }

static void test_work_cancel(void)
{
    cwork_t w = { .runs = 0 };

    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    CHECK(kw_workq_start(&late_wq, "late", late_stack, sizeof(late_stack), 20, KW_CORE(0)) == KW_OK);
    kw_work_init(&w.work, cw_fn);
    kw_thread_sleep(3);                         /* now the worker waits in its queue */
    CHECK(kw_work_submit(&late_wq, &w.work) == 1);
    CHECK(kw_work_submit(&late_wq, &w.work) == 0);
    CHECK(kw_work_cancel(&late_wq, &w.work) == 1);      /* the worker is ready, but its handler has not begun */
    CHECK(kw_work_cancel(&late_wq, &w.work) == 0);
    kw_thread_sleep(3);
    CHECK(w.runs == 0);
    CHECK(kw_work_submit(&late_wq, &w.work) == 1);      /* the worker has survived the wake-up for nothing */
    CHECK(kw_workq_flush(&late_wq, 2000) == KW_OK);
    CHECK(w.runs == 1);
    CHECK(kw_workq_flush(&late_wq, KW_NO_WAIT) == KW_EAGAIN);   /* takes its own item back, out of this frame */
    CHECK(kw_work_submit(&late_wq, &w.work) == 1);
    CHECK(kw_workq_flush(&late_wq, 2000) == KW_OK);
    CHECK(w.runs == 2);

    /* Delayed work: while the delay runs, and when it is over but the worker has not run. */
    kw_dwork_init(&back.dw, back_fn);
    CHECK(kw_dwork_cancel(&back.dw) == 0);              /* never scheduled */
    CHECK(kw_dwork_schedule(&late_wq, &back.dw, 1000000) == KW_OK);
    CHECK(kw_dwork_cancel(&back.dw) == 1);
    CHECK(kw_dwork_cancel(&back.dw) == 0);
    CHECK(kw_dwork_schedule(&late_wq, &back.dw, 1) == KW_OK);
    while (!__atomic_load_n(&back.dw.work.pending, __ATOMIC_ACQUIRE))
        kw_arch_cpu_relax();
    CHECK(kw_dwork_cancel(&back.dw) == 1);
    CHECK(kw_dwork_cancel(&back.dw) == 0);
    kw_thread_sleep(3);
    CHECK(runs_now() == 0);
    CHECK(kw_dwork_schedule(&late_wq, &back.dw, 0) == 1);
    CHECK(kw_workq_flush(&late_wq, 2000) == KW_OK);
    CHECK(runs_now() == 1 && kw_dwork_cancel(&back.dw) == 0);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* The callback of the delay, begun long before it does anything: the moment that a cancel on another core must not see. */
static void (*expired)(void *);
static void slow_expired(void *arg)
{
    uint32_t i;

    for (i = 0; i < 2000u; i++)
        kw_arch_cpu_relax();
    expired(arg);
}

/* A cancel around the tick that ends the delay, from another core than the one with the timers. 1: the handler does not run
 * and nobody touches the memory again. 0: it runs once, and a flush waits for it: nothing is queued behind the cancel. */
static void test_dwork_cancel_race(void)
{
    uint32_t round, i, before, wrong = 0, reused = 0, taken = 0;

    CHECK(kw_thread_set_affinity(NULL, KW_CORE(NCORES - 1u)) == KW_OK);
    for (round = 0; round < 1500u; round++) {
        before = runs_now();
        kw_dwork_init(&back.dw, back_fn);
        expired = back.dw.timer.cb;
        if (round % 2u)
            back.dw.timer.cb = slow_expired;
        (void)kw_dwork_schedule(&wq, &back.dw, 1);
        while (__atomic_load_n(&back.dw.timer.to.active, __ATOMIC_RELAXED) && round % 8u)
            kw_arch_cpu_relax();
        for (i = 0; i < round % 64u; i++)
            kw_arch_cpu_relax();
        if (kw_dwork_cancel(&back.dw)) {
            taken++;
            memset(&back, 0x5A, sizeof(back));
            for (i = 0; i < 500u; i++)
                kw_arch_cpu_relax();
            for (i = 0; i < sizeof(back); i++)
                reused += ((volatile uint8_t *)&back)[i] != 0x5Au;
            wrong += runs_now() != before;
        } else {
            wrong += kw_workq_flush(&wq, 2000) != KW_OK || runs_now() != before + 1u;
        }
    }
    CHECK(wrong == 0);
    CHECK(reused == 0);
    CHECK(taken >= 1500u / 8u - 100u);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* ---- the most actors ----------------------------------------------------- */
static int st_idle(kw_actor_t *a, const kw_event_t *e) { (void)a; (void)e; return KW_IGNORED; }

static void test_actor_limit(void)
{
    static kw_actor_t more[KW_CFG_FW_MAX_ACTORS];
    static uint32_t more_stack[KW_CFG_FW_MAX_ACTORS][STACK_WORDS];
    static const kw_event_t *more_q[KW_CFG_FW_MAX_ACTORS][1];
    int n = 0, r = KW_OK;

    while (n < KW_CFG_FW_MAX_ACTORS && r == KW_OK) {
        r = kw_actor_start(&more[n], "idle", 20, KW_AFFINITY_ANY, more_stack[n], sizeof(more_stack[n]), more_q[n], 1, st_idle);
        n += r == KW_OK;
    }
    CHECK(r == KW_ENOMEM);
    CHECK(n == KW_CFG_FW_MAX_ACTORS - 2);       /* test_framework() has started two */
}

KW_TESTS_BEGIN
    KW_TEST(test_framework)
    KW_TEST(test_shared_events)
    KW_TEST(test_workq)
    KW_TEST(test_work_cancel)
    KW_TEST(test_dwork_cancel_race)
    KW_TEST(test_actor_limit)
KW_TESTS_END
