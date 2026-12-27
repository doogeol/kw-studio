/* kw-rtos host tests: event framework, work queues.
 * kw-rtos 이벤트 프레임워크와 작업 큐의 호스트 테스트. */
#include "kw_test_pool.h"
#include <kw/kw_fw.h>
#include <kw/kw_work.h>
#include <kw/kw_arch.h>

/* ---- 11. event framework -----------------------------------------------
 * 11. 이벤트 프레임워크 */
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
    CHECK(kw_publish(&news) == 0);              /* both go to st_playing / 둘 다 st_playing으로 전이한다 */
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
    /* Every pooled event was returned: the whole pool can be allocated.
     * 풀의 모든 이벤트를 반환했으므로 풀 전체를 할당할 수 있다. */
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
 * A lost count keeps a block for ever or frees it while somebody still reads it.
 * 수신자가 둘인 풀 이벤트다. 발행자가 참조 수를 늘리는 동안 다른 코어의 액터들은 줄인다. 갱신을 빠뜨리면 블록이 영원히 남거나
 * 누군가 읽는 중에 해제된다. */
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
        (void)kw_publish(&b->super);            /* dropped for an actor whose queue is full
                                                 * 큐가 가득 찬 액터에는 전달하지 않는다 */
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

/* ---- 24. work queues ---------------------------------------------------
 * 24. 작업 큐 */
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
        kw_work_submit(&wq, w);                 /* resubmit from the handler / 핸들러에서 다시 제출한다 */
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
        CHECK(kw_sys_workq.thread.base_prio == KW_PRIO_LOWEST - 1);     /* KW_CFG_SYS_WORKQ_PRIO 255
             * KW_CFG_SYS_WORKQ_PRIO 값은 255다 */
    }
    kw_sem_init(&slow_gate, 0, 1);
    for (i = 0; i < 8; i++) {
        kw_work_init(&cw[i].work, cw_fn);
        cw[i].runs = 0;
    }
    kw_work_init(&slow_work.work, slow_fn);  slow_work.runs = 0;
    kw_work_init(&self_work.work, self_fn);  self_work.runs = 0;

    /* Submitted from interrupts, run in the worker thread.
     * 인터럽트에서 제출하고 작업 스레드에서 실행한다. */
    for (i = 0; i < 8; i++)
        kw_sim_isr(i % NCORES, isr_submit, &cw[i].work);
    CHECK(kw_workq_flush(&wq, 2000) == KW_OK);
    for (i = 0; i < 8; i++)
        CHECK(cw[i].runs == 1);

    /* While the worker is busy: double submit runs once, cancel removes.
     * 작업 스레드가 바쁠 때 두 번 제출해도 한 번 실행되며 취소하면 큐에서 빠진다. */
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

    /* Delayed work on the system work queue.
     * 시스템 작업 큐의 지연 작업. */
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
    CHECK(dwork_runs == 1);                     /* cancelled in time / 제때 취소했다 */
}

/* ---- cancel ----------------------------------------------------------------
 * 취소 */
/* The worker is less urgent than the runner and on its core: it waits for work, gets ready, and does not run before the
 * runner waits.
 * 작업 스레드는 테스트 실행 스레드와 같은 코어에서 더 낮은 우선순위로 동작한다. 작업을 기다리다 준비 상태가 되어도 실행
 * 스레드가 대기할 때까지 실행되지 않는다. */
static kw_workq_t late_wq;
static uint32_t late_stack[STACK_WORDS];
static struct { kw_dwork_t dw; } back;           /* memory that is used for something else after a cancel
                                                  * 취소 후 다른 용도로 쓰는 메모리 */
static uint32_t back_runs;

static void back_fn(kw_work_t *w) { (void)w; (void)__atomic_add_fetch(&back_runs, 1, __ATOMIC_RELAXED); }
static uint32_t runs_now(void) { return __atomic_load_n(&back_runs, __ATOMIC_RELAXED); }

static void test_work_cancel(void)
{
    cwork_t w = { .runs = 0 };

    CHECK(kw_thread_set_affinity(NULL, KW_CORE(0)) == KW_OK);
    CHECK(kw_workq_start(&late_wq, "late", late_stack, sizeof(late_stack), 20, KW_CORE(0)) == KW_OK);
    kw_work_init(&w.work, cw_fn);
    kw_thread_sleep(3);                         /* now the worker waits in its queue / 이제 작업 스레드가 큐에서 기다린다 */
    CHECK(kw_work_submit(&late_wq, &w.work) == 1);
    CHECK(kw_work_submit(&late_wq, &w.work) == 0);
    CHECK(kw_work_cancel(&late_wq, &w.work) == 1);      /* the worker is ready, but its handler has not begun
                                                         * 작업 스레드가 준비됐지만 핸들러는 아직 시작하지 않았다 */
    CHECK(kw_work_cancel(&late_wq, &w.work) == 0);
    kw_thread_sleep(3);
    CHECK(w.runs == 0);
    CHECK(kw_work_submit(&late_wq, &w.work) == 1);      /* the worker has survived the wake-up for nothing
                                                         * 작업 스레드가 할 일 없이 깨어나도 살아 있다 */
    CHECK(kw_workq_flush(&late_wq, 2000) == KW_OK);
    CHECK(w.runs == 1);
    CHECK(kw_workq_flush(&late_wq, KW_NO_WAIT) == KW_EAGAIN);   /* takes its own item back, out of this frame
                                                                 * 이 프레임에서 자기 항목을 회수한다 */
    CHECK(kw_work_submit(&late_wq, &w.work) == 1);
    CHECK(kw_workq_flush(&late_wq, 2000) == KW_OK);
    CHECK(w.runs == 2);

    /* Delayed work: while the delay runs, and when it is over but the worker has not run.
     * 지연 시간 중과 지연이 끝났지만 작업 스레드가 아직 실행되지 않은 시점에서 지연 작업을 시험한다. */
    kw_dwork_init(&back.dw, back_fn);
    CHECK(kw_dwork_cancel(&back.dw) == 0);              /* never scheduled / 한 번도 예약하지 않았다 */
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

/* The callback of the delay, begun long before it does anything: the moment that a cancel on another core must not see.
 * 지연 콜백이 실제 작업보다 한참 먼저 시작한 순간이다. 다른 코어의 취소 작업에 이 상태가 보이면 안 된다. */
static void (*expired)(void *);
static void slow_expired(void *arg)
{
    uint32_t i;

    for (i = 0; i < 2000u; i++)
        kw_arch_cpu_relax();
    expired(arg);
}

/* A cancel around the tick that ends the delay, from another core than the one with the timers. 1: the handler does not run
 * and nobody touches the memory again. 0: it runs once, and a flush waits for it: nothing is queued behind the cancel.
 * 지연이 끝나는 틱 전후에 타이머를 처리하는 코어와 다른 코어에서 취소한다. 1이면 핸들러가 실행되지 않고 아무도 그 메모리를
 * 다시 건드리지 않는다. 0이면 한 번 실행되고 flush가 기다린다. 취소 뒤에 큐에 남는 작업은 없다. */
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

/* ---- the most actors -----------------------------------------------------
 * 최대 액터 수 */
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
    CHECK(n == KW_CFG_FW_MAX_ACTORS - 2);       /* test_framework() has started two / test_framework()가 이미 둘을 시작했다 */
}

KW_TESTS_BEGIN
    KW_TEST(test_framework)
    KW_TEST(test_shared_events)
    KW_TEST(test_workq)
    KW_TEST(test_work_cancel)
    KW_TEST(test_dwork_cancel_race)
    KW_TEST(test_actor_limit)
KW_TESTS_END
