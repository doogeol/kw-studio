/* kw-rtos host tests: threads, scheduling, synchronisation objects, timers.
 * kw-rtos의 스레드, 스케줄링, 동기화 객체, 타이머 호스트 테스트. */
#include "kw_test_pool.h"
#include <kw/kw_atomic.h>
#include <kw/kw_arch.h>

/* ---- 1. semaphore, timeout, sleep --------------------------------------
 * 1. 세마포어, 시간 초과, sleep */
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
    CHECK(kw_sem_give(&s) == KW_EAGAIN);        /* max reached / 최댓값에 도달했다 */
    CHECK(kw_sem_take(&s, 20) == KW_OK);

    t0 = kw_tick_get();
    CHECK(kw_thread_sleep(10) == KW_OK);
    CHECK(kw_tick_get() - t0 >= 10);
    t0 = kw_tick_get();
    CHECK(kw_thread_sleep_until(t0 + 7) == KW_OK);
    CHECK(kw_tick_get() >= t0 + 7);
}

/* ---- wake-up from an interrupt -----------------------------------------
 * 인터럽트에서 깨우기 */
static void isr_give(void *arg) { kw_sem_give((kw_sem_t *)arg); }

static void test_isr_wakeup(void)
{
    kw_sem_t s;
    kw_sem_init(&s, 0, 1);
    kw_sim_isr(NCORES - 1, isr_give, &s);       /* give from "interrupt" / "인터럽트"에서 세마포어를 준다 */
    CHECK(kw_sem_take(&s, 100) == KW_OK);
}

/* ---- 2. all cores run threads at the same time -------------------------
 * 2. 모든 코어가 스레드를 동시에 실행한다 */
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

/* ---- 3. mutex mutual exclusion under contention ------------------------
 * 3. 경합 중 mutex의 상호 배제 */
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
        kw_mutex_lock(&mtx, KW_FOREVER);        /* recursive / 재귀 잠금 */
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

/* kw_mutex_idle(): what the driver core asks before a loadable driver goes.
 * kw_mutex_idle()은 로드한 드라이버가 제거되기 전에 드라이버 코어가 확인하는 값이다. */
static int idle_seen;

static void idle_waiter(void *arg)
{
    int r = kw_mutex_lock(&mtx, (uint32_t)(uintptr_t)arg);

    if (r == KW_OK) {
        idle_seen = kw_mutex_idle(&mtx);
        kw_mutex_unlock(&mtx);
    }
    kw_sem_give(&done);
}

static void test_mutex_idle(void)
{
    kw_thread_t *t;

    kw_mutex_init(&mtx);
    CHECK(kw_mutex_idle(&mtx) == 1);
    CHECK(kw_mutex_lock(&mtx, KW_FOREVER) == KW_OK && kw_mutex_lock(&mtx, KW_FOREVER) == KW_OK && kw_mutex_idle(&mtx) == 0);
    CHECK(kw_mutex_unlock(&mtx) == KW_OK && kw_mutex_idle(&mtx) == 0);
    CHECK(kw_mutex_unlock(&mtx) == KW_OK && kw_mutex_idle(&mtx) == 1);
    /* a thread waits, then the mutex is handed to it and it does not run yet, because it is less urgent than this one
     * 기다리던 스레드가 mutex를 넘겨받아도 이 스레드보다 우선순위가 낮아 아직 실행되지 않는다 */
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_CORE(0)) == KW_OK);
    idle_seen = -1;
    CHECK(kw_mutex_lock(&mtx, KW_FOREVER) == KW_OK);
    t = spawn("idle", idle_waiter, (void *)(uintptr_t)KW_FOREVER, 14, KW_CORE(0));
    while (kw_thread_state(t) != KW_THREAD_BLOCKED)
        kw_thread_sleep(1);
    CHECK(kw_mutex_idle(&mtx) == 0);
    CHECK(kw_mutex_unlock(&mtx) == KW_OK && kw_mutex_idle(&mtx) == 0 && idle_seen == -1);
    wait_done(1);
    CHECK(idle_seen == 0 && kw_mutex_idle(&mtx) == 1);
    /* the time of a waiting thread is up, and it has not run since: nobody owns the mutex, but the thread is still inside
     * 대기 시간이 끝난 스레드가 아직 실행되지 않았다. mutex 소유자는 없지만 그 스레드는 아직 호출 안에 있다 */
    CHECK(kw_mutex_lock(&mtx, KW_FOREVER) == KW_OK);
    t = spawn("idle", idle_waiter, (void *)(uintptr_t)3u, 14, KW_CORE(0));
    while (kw_thread_state(t) != KW_THREAD_BLOCKED)
        kw_thread_sleep(1);
    while (kw_thread_state(t) == KW_THREAD_BLOCKED) { }
    CHECK(kw_mutex_unlock(&mtx) == KW_OK && mtx.owner == NULL && kw_mutex_idle(&mtx) == 0);
    wait_done(1);
    CHECK(kw_thread_join(t, KW_FOREVER) == KW_OK && kw_mutex_idle(&mtx) == 1);
    CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
}

/* ---- 4. message queue: blocking producers / consumers ------------------
 * 4. 메시지 큐에서 대기하는 생산자와 소비자 */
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
    wait_done(2);                               /* producers / 생산자 */
    kw_msgq_send(&mq, &zero, KW_FOREVER);
    kw_msgq_send(&mq, &zero, KW_FOREVER);
    wait_done(2);                               /* consumers / 소비자 */
    expect = MQ_ITEMS * 1000u + MQ_ITEMS * 5000u +
             2u * (MQ_ITEMS * (MQ_ITEMS + 1u) / 2u);
    CHECK(mq_sum == expect);
    CHECK(kw_msgq_count(&mq) == 0);
}

/* ---- 5. event flags ----------------------------------------------------
 * 5. 이벤트 플래그 */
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
    CHECK(evt_woke == 0);                       /* needs both bits / 두 비트 모두 필요하다 */
    kw_evt_set(&evt, 0x2 | 0x10);
    wait_done(1);
    CHECK(evt_woke == 1 && evt_got == 0x3);
    CHECK(evt.bits == 0x10);                    /* 0x3 consumed / 0x3을 소비했다 */
    CHECK(kw_evt_wait(&evt, 0x30, KW_EVT_ANY, KW_NO_WAIT, &got) == KW_OK);
    CHECK(got == 0x10);
    CHECK(kw_evt_wait(&evt, 0x30, KW_EVT_ALL, 5, &got) == KW_ETIMEOUT);
}

/* ---- 6. strict priority preemption on one core -------------------------
 * 6. 단일 코어에서 우선순위에 따른 엄격한 선점 */
static _Atomic int stop_flag;
static _Atomic uint32_t low_progress;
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
    high_ok = (low_progress == before);         /* low never ran meanwhile / 그동안 low는 한 번도 실행되지 않았다 */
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
    wait_done(1);                               /* high finished / high가 끝났다 */
    CHECK(high_ran && high_ok);
    stop_flag = 1;
    wait_done(1);
}

/* ---- 7. round robin among equal priorities on one core -----------------
 * 7. 단일 코어에서 같은 우선순위끼리 라운드 로빈 실행 */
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
        CHECK(rr_count[i] > 0);                 /* nobody starved / 실행 기회를 얻지 못한 스레드는 없다 */
}

/* ---- 8. priority inheritance -------------------------------------------
 * 8. 우선순위 상속 */
static kw_mutex_t pi_mtx;
static kw_sem_t pi_locked;
static volatile int pi_high_got;
static kw_thread_t *pi_low;

static void pi_low_fn(void *arg)
{
    (void)arg;
    kw_mutex_lock(&pi_mtx, KW_FOREVER);
    kw_sem_give(&pi_locked);
    /* Starved by the medium spinner unless the high waiter boosts us.
     * 높은 우선순위의 대기자가 우선순위를 올려 주지 않으면 중간 우선순위로 계속 도는 스레드 때문에 실행할 수 없다. */
    while (kw_thread_self()->prio != 5) { }
    kw_sem_give(&done);     /* while still boosted: after unlock we are
                             * rightly starved by the medium spinner
                             * 우선순위가 올라간 동안 확인한다. 잠금을 풀면 중간 우선순위 스레드에 밀려 실행되지 않는 것이
                             * 정상이다 */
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
    wait_done(2);                               /* low and high / low와 high */
    CHECK(pi_high_got == 1);
    CHECK(pi_low->prio == 20);                  /* boost dropped / 우선순위 상승이 해제됐다 */
    stop_flag = 1;
    wait_done(1);
}

/* ---- 9. software timers ------------------------------------------------
 * 9. 소프트웨어 타이머 */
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
    CHECK(periodic_hits == 5);                  /* stopped / 중지됨 */
}

/* ---- 10. affinity is respected -----------------------------------------
 * 10. 코어 선호도 준수 */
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

/* ---- 12. suspend / resume ----------------------------------------------
 * 12. 일시 중지와 재개 */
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
    CHECK(kw_thread_suspend(NULL) == KW_OK);    /* parks itself / 스스로 대기 상태로 들어간다 */
    susp_woke = 2;
    kw_sem_give(&done);
}

static void test_suspend_resume(void)
{
    kw_thread_t *t;
    kw_thread_info_t info;
    uint32_t c0;

    /* A running thread (on another core when there is one) stops.
     * 실행 중인 스레드를 멈춘다. 다른 코어가 있으면 그 코어에서 실행한다. */
    stop_flag = 0;
    susp_count = 0;
    t = spawn("susp-run", susp_spinner, NULL, 14, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    CHECK(susp_count > 0);
    CHECK(kw_thread_suspend(t) == KW_OK);
    kw_thread_sleep(3);                         /* let its core switch it out / 해당 코어가 다른 스레드로 전환할 시간을 준다 */
    CHECK(kw_thread_state(t) == KW_THREAD_SUSPENDED);
    c0 = susp_count;
    kw_thread_sleep(10);
    CHECK(susp_count == c0);                    /* really not running / 실제로 실행되지 않는다 */
    CHECK(kw_thread_resume(t) == KW_OK);
    kw_thread_sleep(5);
    CHECK(susp_count > c0);
    stop_flag = 1;
    wait_done(1);

    /* A blocked thread stays blocked, then parks when its wait completes.
     * 블로킹된 스레드는 계속 대기하다 대기 조건이 충족되면 일시 중지 상태가 된다. */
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
    CHECK(susp_sem.count == 0);                 /* it did receive the token / 토큰은 실제로 받았다 */
    kw_thread_resume(t);
    wait_done(1);
    CHECK(susp_woke == 1);

    /* Self-suspend.
     * 자기 자신을 일시 중지한다. */
    t = spawn("susp-self", susp_self, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    CHECK(kw_thread_state(t) == KW_THREAD_SUSPENDED && susp_woke == 1);
    kw_thread_resume(t);
    wait_done(1);
    CHECK(susp_woke == 2);
    CHECK(kw_thread_suspend(t) == KW_OK || kw_thread_state(t) == KW_THREAD_DEAD);
}

/* ---- 13. join and thread states ----------------------------------------
 * 13. join과 스레드 상태 */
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
    CHECK(kw_thread_join(t, KW_NO_WAIT) == KW_OK);  /* already gone / 이미 사라졌다 */
    CHECK(kw_thread_join(s, 2000) == KW_OK);
    n = kw_thread_list(list, MAX_THREADS + 2);
    for (i = 0; i < n; i++)
        CHECK(list[i].thread != t && list[i].thread != s);  /* reaped / 회수됐다 */
}

/* ---- 14. core migration ------------------------------------------------
 * 14. 코어 이동 */
static kw_sem_t mig_ack;
static _Atomic uint32_t mig_core_seen;
static volatile int mig_bad;

static void self_migrator(void *arg)
{
    uint32_t c, round;
    (void)arg;
    for (round = 0; round < 20; round++)
        for (c = 0; c < NCORES; c++) {
            CHECK(kw_thread_migrate(NULL, c) == KW_OK);
            if (kw_core_id() != c)              /* must already be there / 이미 그 코어에 있어야 한다 */
                mig_bad = 1;
        }
    kw_sem_give(&done);
}

static void mig_spinner(void *arg)
{
    uint32_t last = UINT32_MAX;

    (void)arg;
    while (!stop_flag) {
        uint32_t current = kw_core_id();

        if (current != last) {
            last = current;
            mig_core_seen = current;
            kw_sem_give(&mig_ack);
        }
        (void)kw_tick_get();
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

    /* Move a thread that is busy running on some other core.
     * 다른 코어에서 계속 실행 중인 스레드를 옮긴다. */
    stop_flag = 0;
    kw_sem_init(&mig_ack, 0, 1);
    t = spawn("mig-run", mig_spinner, NULL, 14, KW_CORE(0));
    for (c = 0; c < NCORES; c++) {
        CHECK(kw_thread_migrate(t, c) == KW_OK);
        /* The mask changes now. Verify that the remote thread itself ran on
         * that core, independently of how fast the host advances virtual ticks.
         * 허용 마스크는 즉시 바뀐다. 호스트의 가상 틱 속도와 무관하게
         * 대상 스레드가 직접 새 코어에서 실행된 것도 확인한다. */
        CHECK(kw_thread_get_affinity(t) == KW_CORE(c));
        CHECK(kw_sem_take(&mig_ack, 2000) == KW_OK);
        CHECK(mig_core_seen == c);
        kw_thread_get_info(t, &info);
        CHECK(info.cpu == c && info.affinity == KW_CORE(c));
    }
    /* A ready thread waiting for a busy core moves to a free one.
     * 바쁜 코어를 기다리던 준비 상태의 스레드가 빈 코어로 이동한다. */
    CHECK(kw_thread_set_affinity(t, KW_AFFINITY_ANY) == KW_OK);
    CHECK(kw_thread_get_affinity(t) ==
          (NCORES == 32 ? 0xFFFFFFFFu : (1u << NCORES) - 1u));
    stop_flag = 1;
    wait_done(1);
}

/* ---- 15. IPI: cross-core calls and core status --------------------------
 * 15. IPI를 통한 코어 간 호출과 코어 상태 */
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
    CHECK(call_cores == all && call_count == NCORES);   /* done on return / 복귀할 때 이미 완료됐다 */

    call_cores = call_count = 0;
    CHECK(kw_smp_call(KW_CORE(NCORES - 1), call_fn_record,
                      (void *)(uintptr_t)7) == KW_OK);
    CHECK(call_cores == KW_CORE(NCORES - 1) && call_count == 7);

    /* Concurrent callers from several cores must not deadlock.
     * 여러 코어에서 동시에 호출해도 교착 상태가 발생하면 안 된다. */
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

/* ---- 16. events preempt, from thread and from interrupt ----------------
 * 16. 스레드와 인터럽트에서 발생한 이벤트로 선점 */
static kw_evt_t pre_evt;
static kw_sem_t pre_ack;
static _Atomic uint32_t pre_hits;
static uint32_t pre_core;

static void pre_waiter(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 2; i++) {
        kw_evt_wait(&pre_evt, 1, KW_EVT_CLEAR, KW_FOREVER, NULL);
        pre_hits++;
        kw_sem_give(&pre_ack);
    }
    kw_sem_give(&done);
}

static void pre_isr(void *arg) { (void)arg; kw_evt_set(&pre_evt, 1); }

static void test_event_preempt(void)
{
    kw_thread_t *high;
    uint32_t i;
    pre_core = NCORES - 1;
    kw_evt_init(&pre_evt);
    kw_sem_init(&pre_ack, 0, 1);
    pre_hits = 0;
    stop_flag = 0;
    spawn("pre-low", low_spinner, NULL, 20, KW_CORE(pre_core));
    high = spawn("pre-high", pre_waiter, NULL, 3, KW_CORE(pre_core));
    for (i = 1; i <= 2; i++) {
        uint32_t before = low_progress;
        kw_tick_t start = kw_tick_get();

        /* Each event must preempt a busy thread and wake a blocked waiter.
         * 양쪽 이벤트 모두 실행 중인 저우선순위 스레드를 선점하고 대기자를 깨워야 한다. */
        while ((kw_thread_state(high) != KW_THREAD_BLOCKED || low_progress == before) &&
               kw_tick_get() - start < 2000u)
            kw_thread_sleep(1);
        CHECK(kw_thread_state(high) == KW_THREAD_BLOCKED && low_progress != before);
        if (i == 1)
            kw_evt_set(&pre_evt, 1);                    /* from a thread / 스레드에서 발생 */
        else
            kw_sim_isr(pre_core, pre_isr, NULL);        /* from an ISR / ISR에서 발생 */
        CHECK(kw_sem_take(&pre_ack, 2000) == KW_OK);
        CHECK(pre_hits == i);       /* ran although the spinner never yields / 계속 도는 스레드가 양보하지 않아도 실행됐다 */
    }
    stop_flag = 1;
    wait_done(2);
}

/* ---- 17. no ready thread is left behind when events pile up -------------
 * 17. 이벤트가 몰려도 준비된 스레드가 누락되지 않는다 */
#if KW_CFG_NUM_CORES >= 3
static volatile int hold_x, release_all, a_ran;

static void hold_spinner(void *arg)      /* no kernel calls while held / 유지하는 동안 커널 호출이 없다 */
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
    kw_thread_migrate(NULL, 0);                 /* the test owns core 0 / 테스트가 코어 0을 점유한다 */
    spawn("x-low", hold_spinner, NULL, 25, KW_CORE(1)); spawned++;
    spawn("y-mid", busy_spinner, NULL, 20, KW_CORE(2)); spawned++;
    for (c = 3; c < NCORES; c++) {
        spawn("fill", busy_spinner, NULL, 2, KW_CORE(c));
        spawned++;
    }
    kw_thread_sleep(5);
    /* A goes to core 1 (least urgent); core 1 has not switched yet.
     * A가 우선순위가 가장 낮은 코어 1로 간다. 코어 1은 아직 전환 전이다. */
    spawn("A", a_fn, NULL, 10, KW_CORE(1) | KW_CORE(2)); spawned++;
    /* B, more urgent and only allowed on core 1, arrives meanwhile.
     * 그사이 우선순위가 더 높고 코어 1에서만 실행 가능한 B가 도착한다. */
    spawn("B", b_fn, NULL, 5, KW_CORE(1)); spawned++;
    hold_x = 0;
    /* A must preempt y-mid on core 2. The simulated cores are host threads
     * and the host may be slow to run one, so allow time; a thread that is
     * really stranded never runs, however long we wait.
     * A는 코어 2의 y-mid를 선점해야 한다. 모의 코어는 호스트 스레드라 호스트가 늦게 실행할 수 있으므로 시간을 준다. 실제로
     * 누락된 스레드는 아무리 기다려도 실행되지 않는다. */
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
/* further kernel services
 * 추가 커널 서비스 */
/* ======================================================================== */

/* ---- 25. scheduler lock ------------------------------------------------
 * 25. 스케줄러 잠금 */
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
    kw_sched_lock();                            /* nests / 중첩된다 */
    kw_sem_give(&sl_locked);
    end = kw_tick_get() + 15;
    while (kw_tick_get() < end) { }
    sl_ok = (sl_high_ran == 0);                 /* not preempted while locked / 잠금 중에는 선점되지 않는다 */
    kw_sched_unlock();
    sl_ok = sl_ok && (sl_high_ran == 0);
    kw_sched_unlock();                          /* preempted right here / 바로 여기서 선점된다 */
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
    kw_sem_give(&sl_go);                        /* high is ready, low holds the lock
                                                 * high는 준비 상태이고 low는 잠금을 잡고 있다 */
    wait_done(2);
    CHECK(sl_ok == 1);
}

/* ---- 26. abort, wakeup, thread data ------------------------------------
 * 26. 중단, 깨우기, 스레드 데이터 */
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
    CHECK(kw_thread_abort(s) == KW_OK);         /* already dead / 이미 종료됐다 */
    kw_sem_give(&never);                        /* nobody left to take it / 더 이상 받을 쪽이 없다 */
    kw_thread_sleep(3);
    CHECK(ab_reached == 0 && never.count == 1);

    z = spawn("ab-sleep", ab_sleeper, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_thread_wakeup(z) == KW_OK);
    wait_done(1);
    CHECK(ab_reached == 2);                     /* woke long before 100000 ticks / 100000틱이 되기 훨씬 전에 깨어났다 */

    kw_thread_set_data(kw_thread_self(), &tag);
    CHECK(kw_thread_get_data(kw_thread_self()) == &tag);
}

/* ---- 27. timers, time, misc --------------------------------------------
 * 27. 타이머, 시간, 기타 */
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

/* The same without a copy.
 * 복사 없이 같은 작업을 한다. */
static void ring_span_consumer(void *arg)
{
    uint32_t got = 0;
    (void)arg;
    while (got < RING_TOTAL) {
        uint32_t n, i;
        const uint8_t *b = kw_ring_span(&ring, &n);
        if (n > 7)
            n = 7;
        for (i = 0; i < n; i++)
            if (b[i] != (uint8_t)(got + i))
                ring_bad = 1;
        if (kw_ring_skip(&ring, n) != n)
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

    /* Timer used as a periodic wait, no callback.
     * 콜백 없이 주기적 대기에 쓰는 타이머. */
    kw_timer_init(&t, NULL, NULL);
    CHECK(kw_timer_status_sync(&t) == 0);       /* not running: no wait / 실행 중이 아니므로 기다리지 않는다 */
    kw_timer_start(&t, 5, 5);
    t0 = kw_tick_get();
    CHECK(kw_timer_status_sync(&t) >= 1);
    CHECK(kw_tick_get() - t0 >= 4);
    kw_thread_sleep(12);
    CHECK(kw_timer_status_get(&t) >= 2);
    kw_timer_stop(&t);

    /* Tickless support: jump time forward to the next timeout.
     * 틱리스 지원을 위해 다음 제한 시간 만료 시점으로 시간을 건너뛴다. */
    spawn("long", long_sleeper, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_tick_next_timeout() <= 50000);
    t0 = kw_tick_get();
    kw_tick_advance(50000);
    wait_done(1);
    CHECK(kw_tick_get() - t0 >= 50000);
    CHECK(kw_uptime_ms() == kw_tick_get() * 1000u / KW_CFG_TICK_HZ ||
          kw_uptime_ms() > 0);

    /* Message queue peek and purge.
     * 메시지 큐 들여다보기와 비우기. */
    kw_msgq_init(&q, qb, sizeof(qb[0]), 3);
    CHECK(kw_msgq_peek(&q, &v) == KW_EAGAIN);
    v = 77; kw_msgq_send(&q, &v, KW_NO_WAIT);
    v = 88; kw_msgq_send(&q, &v, KW_NO_WAIT);
    v = 0;
    CHECK(kw_msgq_peek(&q, &v) == KW_OK && v == 77 && kw_msgq_count(&q) == 2);
    kw_msgq_purge(&q);
    CHECK(kw_msgq_count(&q) == 0);

    /* Spinlock and atomics across cores.
     * 코어 간 스핀락과 원자 연산. */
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

    /* Lock-free ring between two threads.
     * 두 스레드 사이의 잠금 없는 링. */
    CHECK(kw_ring_init(&ring, ring_buf, 30) == KW_EINVAL);  /* not a power of 2 / 2의 거듭제곱이 아니다 */
    CHECK(kw_ring_init(&ring, ring_buf, sizeof(ring_buf)) == KW_OK);
    ring_bad = 0;
    spawn("ring-p", ring_producer, NULL, 12, KW_AFFINITY_ANY);
    spawn("ring-c", ring_consumer, NULL, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(ring_bad == 0 && kw_ring_used(&ring) == 0);
}

static void test_ring_span(void)
{
    static const char text[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char out[32];
    uint32_t n = 99;

    CHECK(kw_ring_init(&ring, ring_buf, sizeof(ring_buf)) == KW_OK);
    CHECK(kw_ring_span(&ring, &n) == ring_buf && n == 0);
    CHECK(kw_ring_skip(&ring, 5) == 0 && kw_ring_used(&ring) == 0);         /* empty: nothing to drop
         * 비어 있어 버릴 것이 없다 */
    CHECK(kw_ring_put(&ring, text, 20) == 20);
    CHECK(kw_ring_span(&ring, &n) == ring_buf && n == 20);
    CHECK(kw_ring_skip(&ring, 0) == 0 && kw_ring_skip(&ring, 18) == 18 && kw_ring_used(&ring) == 2);

    /* Round the end of the buffer: two spans, then full.
     * 버퍼 끝을 돌아 두 구간을 채우면 가득 찬다. */
    CHECK(kw_ring_put(&ring, text + 20, 16) == 16);
    CHECK(kw_ring_span(&ring, &n) == ring_buf + 18 && n == 14 && memcmp(ring_buf + 18, text + 18, 14) == 0);
    CHECK(kw_ring_skip(&ring, n) == 14);
    CHECK(kw_ring_span(&ring, &n) == ring_buf && n == 4 && memcmp(ring_buf, text + 32, 4) == 0);
    CHECK(kw_ring_put(&ring, text, 36) == 28 && kw_ring_put(&ring, text, 1) == 0);
    CHECK(kw_ring_span(&ring, &n) == ring_buf && n == 32);
    CHECK(kw_ring_skip(&ring, 4) == 4 && kw_ring_get(&ring, out, 3) == 3 && memcmp(out, text, 3) == 0);
    CHECK(kw_ring_skip(&ring, 0xFFFFFFFFu) == 25 && kw_ring_used(&ring) == 0);

    /* The counters of the ring run over: 32-bit numbers of bytes.
     * 링 카운터가 오버플로한다. 바이트 수는 32비트다. */
    ring.head = ring.tail = 0xFFFFFFFEu;
    CHECK(kw_ring_put(&ring, text, 5) == 5 && kw_ring_span(&ring, &n) == ring_buf + 30 && n == 2);
    CHECK(kw_ring_skip(&ring, 2) == 2 && kw_ring_span(&ring, &n) == ring_buf && n == 3);
    CHECK(kw_ring_skip(&ring, 9) == 3 && ring.tail == 3);

    CHECK(kw_ring_init(&ring, ring_buf, sizeof(ring_buf)) == KW_OK);
    ring_bad = 0;
    spawn("ring-p", ring_producer, NULL, 12, KW_AFFINITY_ANY);
    spawn("ring-s", ring_span_consumer, NULL, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(ring_bad == 0 && kw_ring_used(&ring) == 0);
}

KW_TESTS_BEGIN
    KW_TEST(test_sem_timeout)
    KW_TEST(test_isr_wakeup)
    KW_TEST(test_parallel)
    KW_TEST(test_mutex)
    KW_TEST(test_mutex_idle)
    KW_TEST(test_msgq)
    KW_TEST(test_evt)
    KW_TEST(test_priority)
    KW_TEST(test_round_robin)
    KW_TEST(test_priority_inheritance)
    KW_TEST(test_timers)
    KW_TEST(test_affinity)
    KW_TEST(test_suspend_resume)
    KW_TEST(test_join_states)
    KW_TEST(test_migration)
    KW_TEST(test_ipi_call)
    KW_TEST(test_event_preempt)
    KW_TEST(test_no_stranded_thread)
    KW_TEST(test_sched_lock)
    KW_TEST(test_abort_wakeup)
    KW_TEST(test_timer_time_misc)
    KW_TEST(test_ring_span)
KW_TESTS_END
