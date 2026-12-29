/* kw-rtos scheduler tests for the per-core run queues: the global priority
 * guarantee, core affinity of a thread at rest (locality), and fair sharing
 * of time between equal threads on different cores. Looks inside the
 * kernel, so it includes the internal header.
 * kw-rtos 코어별 실행 큐의 스케줄러 테스트다. 전체 우선순위 보장, 쉬던 스레드의 코어 유지(지역성), 서로 다른 코어에서 같은
 * 우선순위인 스레드 간 공정한 시간 배분을 확인한다. 커널 내부를 살펴보므로 내부 헤더를 포함한다. */
#include <kw/cpu_kind.h>
#if KW_CPU_KIND == KW_CPU_KIND_HOST
#include <unistd.h>
#endif
#include "kw_test.h"
#include "kw_internal.h"
#include <kw/kw_fault.h>

#define NC KW_CFG_NUM_CORES

#define MAX_T 56
static kw_thread_t thr[MAX_T];
static uint32_t stk[MAX_T][256];
static uint32_t nthr;
static kw_sem_t done;
static volatile int stop;

static kw_thread_t *start(void (*fn)(void *), void *arg, uint8_t prio, uint32_t aff)
{
    kw_thread_t *t = &thr[nthr];
    if (kw_thread_create(t, "sched", fn, arg, stk[nthr], sizeof(stk[0]), prio, aff) != KW_OK)
        return NULL;
    nthr++;
    return t;
}

static void join_all(void)
{
    uint32_t i;
    for (i = 0; i < nthr; i++)
        CHECK(kw_thread_join(&thr[i], 20000) == KW_OK);
    nthr = 0;
}

/* ---- the guarantee -----------------------------------------------------
 * 우선순위 보장 */
/* Under the kernel lock: is some ready thread waiting although a core it
 * may use could run it right now? Cores with a reschedule pending are in
 * the middle of fixing things and do not count. Returns such threads.
 * 커널 잠금을 잡고 허용된 코어에서 즉시 실행할 수 있는데도 기다리는 준비 상태 스레드를 찾는다. 재스케줄이 예정된 코어는 이미
 * 조정 중이므로 제외한다. 이렇게 찾은 스레드를 반환한다. */
static uint32_t count_stranded(void)
{
    kw_key_t key = kw_lock();
    uint32_t bad = 0, c, c2, p;

    for (c = 0; c < NC; c++) {
        struct kw_cpu *home = &kw_cpus[c];
        kw_thread_t *top = NULL;
        if (home->ready_map)
            top = KW_CONTAINER(home->ready_q[__builtin_ctz(home->ready_map)].next,
                               kw_thread_t, node);
        for (p = 0; p < KW_CFG_PRIO_LEVELS; p++) {
            kw_node_t *n;
            for (n = home->ready_q[p].next; n != &home->ready_q[p]; n = n->next) {
                kw_thread_t *t = KW_CONTAINER(n, kw_thread_t, node);
                if (t == top && home->resched)
                    continue;           /* its own core is about to take it / 자기 코어가 곧 가져간다 */
                for (c2 = 0; c2 < NC; c2++) {
                    struct kw_cpu *o = &kw_cpus[c2];
                    if (o->online && !o->resched && (t->affinity & (1u << c2)) &&
                        !kw_cpu_current(o)->sched_lock && kw_cpu_current(o)->prio > t->prio) {
                        bad++;
                        if (getenv("KW_SCHED_DEBUG"))
                            printf("\n   stranded: prio %u state %u aff %08x last %u home %u(top=%d resched=%u cur prio %u lock %u st %u nr %u) -> core %u cur prio %u st %u",
                                   t->prio, t->state, t->affinity, t->last_cpu, c, t == top, home->resched,
                                   kw_cpu_current(home)->prio, kw_cpu_current(home)->sched_lock, kw_cpu_current(home)->state, home->nr_ready,
                                   c2, kw_cpu_current(o)->prio, kw_cpu_current(o)->state);
                        break;
                    }
                }
            }
        }
    }
    kw_unlock(key);
    return bad;
}

static kw_sem_t churn_sem;
static kw_mutex_t churn_mtx;

/* Threads that keep changing what is runnable where.
 * 어느 코어에서 무엇을 실행할 수 있는지 계속 바꾸는 스레드들. */
static void churner(void *arg)
{
    uint32_t seed = (uint32_t)(uintptr_t)arg * 2654435761u + 1u;
    while (!stop) {
        uint32_t r = (seed = seed * 1103515245u + 12345u) >> 16;
        switch (r % 9) {
        case 0: kw_thread_sleep(1 + r % 3); break;
        case 1: kw_thread_yield(); break;
        case 2: (void)kw_sem_take(&churn_sem, 2); break;
        case 3: (void)kw_sem_give(&churn_sem); break;
        case 4:
            if (kw_mutex_lock(&churn_mtx, 3) == KW_OK) {
                (void)kw_tick_get();
                kw_mutex_unlock(&churn_mtx);
            }
            break;
        case 5: kw_thread_set_priority(kw_thread_self(), (uint8_t)(8 + r % 16)); break;
        case 6: kw_thread_set_affinity(NULL, (r >> 4) % 3 ? KW_AFFINITY_ANY
                                              : (1u << ((r >> 6) % NC))); break;
        case 7: kw_sched_lock(); (void)kw_tick_get(); kw_sched_unlock(); break;
        default: { int k; for (k = 0; k < 20; k++) (void)kw_tick_get(); } break;
        }
    }
    kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
    kw_sem_give(&done);
}

static void test_guarantee(void)
{
    uint32_t n = 3 * NC < MAX_T ? 3 * NC : MAX_T, i, samples = 0, stranded = 0, worst = 0;
    uint8_t my_prio = kw_thread_self()->base_prio;

    if (n < 6)
        n = 6;
    stop = 0;
    kw_sem_init(&churn_sem, 0, 4);
    kw_mutex_init(&churn_mtx);
    kw_thread_set_priority(kw_thread_self(), 0);    /* the observer preempts all / 관찰자가 모두 선점한다 */
    for (i = 0; i < n; i++)
        CHECK(start(churner, (void *)(uintptr_t)(i + 1), (uint8_t)(8 + i % 16),
                    KW_AFFINITY_ANY) != NULL);
    for (i = 0; i < 400; i++) {
        uint32_t bad;
        kw_thread_sleep(1);
        bad = count_stranded();
        samples++;
        stranded += bad;
        if (bad > worst)
            worst = bad;
    }
    stop = 1;
    for (i = 0; i < n; i++)
        (void)kw_sem_give(&churn_sem);
    for (i = 0; i < n; i++)
        CHECK(kw_sem_take(&done, 20000) == KW_OK);
    kw_thread_set_priority(kw_thread_self(), my_prio);
    join_all();
    printf("(%u samples, %u stranded) ", (unsigned)samples, (unsigned)stranded);
    CHECK(stranded == 0);
    (void)worst;
}

/* ---- locality ----------------------------------------------------------
 * 지역성 */
static void sleeper(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 200; i++)
        kw_thread_sleep(1);
    kw_sem_give(&done);
}

static void test_locality(void)
{
    kw_thread_t *t = start(sleeper, NULL, 12, KW_AFFINITY_ANY);
    kw_thread_info_t info;

    CHECK(t != NULL);
    CHECK(kw_sem_take(&done, 20000) == KW_OK);
    kw_thread_get_info(t, &info);
    /* It blocked and woke 200 times with other cores free the whole time:
     * it should have kept coming back to the same core.
     * 다른 코어가 계속 비어 있는 동안 200번 블로킹되고 깨어났다. 매번 같은 코어로 돌아왔어야 한다. */
    CHECK(info.switches >= 200);
    CHECK(info.migrations <= 2);
    printf("(%u switches, %u migrations) ", (unsigned)info.switches,
           (unsigned)info.migrations);
    join_all();
}

/* ---- fairness across cores ---------------------------------------------
 * 코어 간 공정성 */
static void spinner(void *arg)
{
    (void)arg;
    while (!stop)
        (void)kw_tick_get();
    kw_sem_give(&done);
}

static void test_fair_share(void)
{
    /* Three equal threads on two cores (one core if that is all there is):
     * each should get about 2/3 (1/3) of a core.
     * 같은 우선순위의 스레드 세 개를 코어 두 개에서 실행한다. 코어가 하나뿐이면 하나만 쓴다. 각자 코어 하나의 약 2/3(단일
     * 코어는 1/3)을 받아야 한다. */
    uint32_t mask = NC >= 3 ? (KW_CORE(NC - 1) | KW_CORE(NC - 2)) : KW_CORE(NC - 1);
    uint32_t window = 600, share = NC >= 3 ? window * 2 / 3 : window / 3, i;
    kw_thread_info_t info[3];

    stop = 0;
    for (i = 0; i < 3; i++)
        CHECK(start(spinner, NULL, 18, mask) != NULL);
    kw_thread_sleep(window);
    stop = 1;
    for (i = 0; i < 3; i++)
        CHECK(kw_sem_take(&done, 20000) == KW_OK);
    printf("(ticks");
    for (i = 0; i < 3; i++) {
        kw_thread_get_info(&thr[i], &info[i]);
        printf(" %u", (unsigned)info[i].run_ticks);
        /* Within half of the ideal share: nobody starves, nobody hogs.
         * 이상적인 배분량의 절반 이내로 차이가 나야 한다. 굶거나 독점하는 스레드가 없어야 한다. */
        CHECK(info[i].run_ticks >= share / 2);
        CHECK(info[i].run_ticks <= share + share / 2);
    }
    printf(" of ideal %u) ", (unsigned)share);
    join_all();
}

/* ---- run queue bookkeeping ---------------------------------------------
 * 실행 큐 상태 관리 */
static void test_queue_accounting(void)
{
    kw_core_info_t ci;
    uint32_t c, waiting = 0, n = NC + 3, i;

    /* More busy threads than cores, all less urgent than this test thread:
     * NC run... minus the core this thread is using; the rest wait.
     * 코어 수보다 많은 스레드가 바쁘게 돌며 모두 이 테스트 스레드보다 우선순위가 낮다. NC개에서 이 스레드가 쓰는 코어 하나를
     * 뺀 만큼 실행되고 나머지는 기다린다. */
    stop = 0;
    for (i = 0; i < n; i++)
        CHECK(start(spinner, NULL, 22, KW_AFFINITY_ANY) != NULL);
    kw_thread_sleep(30);
    {
        kw_key_t key = kw_lock();       /* a consistent snapshot / 일관된 시점의 상태 */
        for (c = 0; c < NC; c++)
            waiting += kw_cpus[c].nr_ready;
        kw_unlock(key);
    }
    CHECK(waiting == n - (NC - 1));     /* this thread holds one core / 이 스레드가 코어 하나를 점유한다 */
    CHECK(kw_core_get_info(0, &ci) == KW_OK && ci.ready <= n);
    stop = 1;
    for (i = 0; i < n; i++)
        CHECK(kw_sem_take(&done, 20000) == KW_OK);
    join_all();
    {
        kw_key_t key = kw_lock();
        waiting = 0;
        for (c = 0; c < NC; c++)
            waiting += kw_cpus[c].nr_ready;
        kw_unlock(key);
    }
    CHECK(waiting == 0);
}

/* ---- direct notifications ----------------------------------------------
 * 직접 알림 */
static volatile uint32_t note_got, note_rounds;
static kw_thread_t *note_thread;

static void note_waiter(void *arg)
{
    uint32_t bits;
    (void)arg;
    while (kw_thread_notify_wait(0x0F, KW_FOREVER, &bits) == KW_OK) {
        note_got |= bits;
        note_rounds++;
        if (bits & 0x8)
            break;
    }
    kw_sem_give(&done);
}

static void note_isr(void *arg)
{
    (void)arg;
    kw_thread_notify(note_thread, 0x2);
}

static void test_notify(void)
{
    uint32_t bits = 0;
    kw_tick_t t0;

    /* On myself: nothing pending, then bits collected and cleared.
     * 자신을 대상으로 처음에는 대기 중인 것이 없다가 비트가 모이고 지워진다. */
    CHECK(kw_thread_notify_wait(0xFF, KW_NO_WAIT, &bits) == KW_EAGAIN);
    t0 = kw_tick_get();
    CHECK(kw_thread_notify_wait(0xFF, 10, &bits) == KW_ETIMEOUT && kw_tick_get() - t0 >= 10);
    kw_thread_notify(kw_thread_self(), 0x5);
    kw_thread_notify(kw_thread_self(), 0x100);
    CHECK(kw_thread_notify_wait(0xFF, KW_NO_WAIT, &bits) == KW_OK && bits == 0x5);
    CHECK(kw_thread_notify_wait(0xFF, KW_NO_WAIT, &bits) == KW_EAGAIN);     /* consumed / 소비됐다 */
    CHECK(kw_thread_notify_wait(0x100, KW_NO_WAIT, &bits) == KW_OK && bits == 0x100);

    note_got = note_rounds = 0;
    note_thread = start(note_waiter, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(kw_thread_state(note_thread) == KW_THREAD_BLOCKED);
    kw_thread_notify(note_thread, 0x10);            /* a bit it is not waiting for / 기다리지 않던 비트 */
    kw_thread_sleep(3);
    CHECK(note_rounds == 0);
    kw_thread_notify(note_thread, 0x1);             /* from a thread / 스레드에서 발생 */
    kw_thread_sleep(3);
    CHECK(note_rounds == 1 && note_got == 0x1);
    kw_sim_isr(0, note_isr, NULL);                  /* from an interrupt / 인터럽트에서 실행한다 */
    kw_thread_sleep(3);
    CHECK(note_rounds == 2 && note_got == 0x3);
    CHECK(kw_thread_wakeup(note_thread) == KW_OK);  /* not a sleeper: no effect / 잠든 스레드가 아니므로 효과가 없다 */
    kw_thread_sleep(3);
    CHECK(note_rounds == 2);
    kw_thread_notify(note_thread, 0x8);
    CHECK(kw_sem_take(&done, 20000) == KW_OK);
    CHECK(note_got == 0xB);
    join_all();
}

/* ---- read-write lock ---------------------------------------------------
 * 읽기·쓰기 잠금 */
static kw_rwlock_t rwl;
static volatile int rw_inside_r, rw_inside_w, rw_max_r, rw_bad;
static volatile uint32_t rw_a, rw_b;                /* always equal when unlocked / 잠금을 풀었을 때는 항상 같다 */

static void rw_reader(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 300; i++) {
        int n;
        kw_rwlock_read_lock(&rwl, KW_FOREVER);
        n = __atomic_add_fetch(&rw_inside_r, 1, __ATOMIC_SEQ_CST);
        if (n > rw_max_r)
            rw_max_r = n;
        if (rw_inside_w || rw_a != rw_b)
            rw_bad = 1;                             /* a writer is in, or half-written data
                                                     * 쓰기 스레드가 들어왔거나 일부만 기록한 데이터다 */
        (void)kw_tick_get();
        if ((i & 15) == 0)
            kw_thread_sleep(1);                     /* hold it for a while / 잠시 유지한다 */
        __atomic_sub_fetch(&rw_inside_r, 1, __ATOMIC_SEQ_CST);
        kw_rwlock_unlock(&rwl);
    }
    kw_sem_give(&done);
}

static void rw_writer(void *arg)
{
    int i;
    (void)arg;
    for (i = 0; i < 100; i++) {
        kw_rwlock_write_lock(&rwl, KW_FOREVER);
        if (__atomic_add_fetch(&rw_inside_w, 1, __ATOMIC_SEQ_CST) != 1 || rw_inside_r)
            rw_bad = 1;                             /* not alone / 혼자가 아니다 */
        rw_a++;
        (void)kw_tick_get();
        rw_b++;
        __atomic_sub_fetch(&rw_inside_w, 1, __ATOMIC_SEQ_CST);
        kw_rwlock_unlock(&rwl);
        kw_thread_yield();
    }
    kw_sem_give(&done);
}

static void rw_hold_read(void *arg)
{
    (void)arg;
    kw_rwlock_read_lock(&rwl, KW_FOREVER);
    kw_sem_give(&done);
    kw_thread_sleep(30);
    kw_rwlock_unlock(&rwl);
    kw_sem_give(&done);
}

static void test_rwlock(void)
{
    int i;

    kw_rwlock_init(&rwl);
    CHECK(kw_rwlock_unlock(&rwl) == KW_EPERM);
    CHECK(kw_rwlock_read_lock(&rwl, KW_NO_WAIT) == KW_OK);
    CHECK(kw_rwlock_read_lock(&rwl, KW_NO_WAIT) == KW_OK);      /* readers share / 읽는 쪽끼리는 공유한다 */
    CHECK(kw_rwlock_write_lock(&rwl, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_rwlock_write_lock(&rwl, 5) == KW_ETIMEOUT);
    CHECK(kw_rwlock_unlock(&rwl) == KW_OK && kw_rwlock_unlock(&rwl) == KW_OK);
    CHECK(kw_rwlock_write_lock(&rwl, KW_NO_WAIT) == KW_OK);
    CHECK(kw_rwlock_read_lock(&rwl, KW_NO_WAIT) == KW_EAGAIN);  /* writer excludes / 쓰는 쪽은 독점한다 */
    CHECK(kw_rwlock_read_lock(&rwl, 5) == KW_ETIMEOUT);
    CHECK(kw_rwlock_unlock(&rwl) == KW_OK);

    /* A writer that gives up must not leave later readers stuck behind it.
     * 쓰기 대기자가 포기해도 그 뒤의 읽기 대기자가 계속 막혀 있으면 안 된다. */
    CHECK(start(rw_hold_read, NULL, 9, KW_AFFINITY_ANY) != NULL);
    CHECK(kw_sem_take(&done, 20000) == KW_OK);                  /* it holds a read lock / 읽기 잠금을 잡고 있다 */
    CHECK(kw_rwlock_write_lock(&rwl, 5) == KW_ETIMEOUT);
    CHECK(kw_rwlock_read_lock(&rwl, 5) == KW_OK);               /* still available to readers / 읽는 쪽은 여전히 이용할 수 있다 */
    CHECK(kw_rwlock_unlock(&rwl) == KW_OK);
    CHECK(kw_sem_take(&done, 20000) == KW_OK);
    join_all();

    rw_inside_r = rw_inside_w = rw_max_r = rw_bad = 0;
    rw_a = rw_b = 0;
    for (i = 0; i < 6; i++)
        CHECK(start(rw_reader, NULL, 12, KW_AFFINITY_ANY) != NULL);
    for (i = 0; i < 2; i++)
        CHECK(start(rw_writer, NULL, 12, KW_AFFINITY_ANY) != NULL);
    for (i = 0; i < 8; i++)
        CHECK(kw_sem_take(&done, 60000) == KW_OK);
    CHECK(rw_bad == 0);
    CHECK(rw_a == 200 && rw_b == 200);                          /* writers were not starved / 쓰는 쪽도 실행 기회를 얻었다 */
    CHECK(rw_max_r >= 2);                                       /* readers really overlapped / 읽는 쪽이 실제로 겹쳤다 */
    CHECK(rwl.readers == 0 && rwl.writer == NULL);
    join_all();
}

/* ---- operations that must not need the kernel lock ---------------------
 * 커널 잠금이 필요 없어야 하는 연산 */
static uint32_t locks_for(void (*fn)(void), uint32_t *ops)
{
    uint32_t before, after;
    kw_key_t key = kw_lock();
    before = kw_lock_stat;
    kw_unlock(key);
    *ops = 0;
    fn();
    key = kw_lock();
    after = kw_lock_stat;
    kw_unlock(key);
    return after - before - 1u;         /* minus our own closing lock / 마지막에 직접 획득한 잠금은 뺀다 */
}

static kw_sem_t lf_sem;
static kw_pool_t lf_pool;
static void *lf_pool_mem[32][2];
static kw_heap_t lf_heap;
static uint8_t lf_heap_mem[2048 + KW_HEAP_OVERHEAD] __attribute__((aligned(8)));
static kw_mutex_t lf_mtx;
static uint32_t lf_ops;

static void lf_fast(void)
{
    uint32_t i;
    for (i = 0; i < 2000; i++) {
        void *a, *b;
        (void)kw_sem_give(&lf_sem);
        (void)kw_sem_take(&lf_sem, KW_FOREVER);
        (void)kw_sem_take(&lf_sem, KW_NO_WAIT);     /* empty: fails, no lock / 비어 있어 잠금 없이 실패한다 */
        a = kw_pool_alloc(&lf_pool);
        kw_pool_free(&lf_pool, a);
        b = kw_heap_alloc(&lf_heap, 100, KW_NO_WAIT);
        kw_heap_free(&lf_heap, b);
        (void)kw_tick_get();
        (void)kw_time_us();
        (void)kw_thread_self();
        lf_ops += 10;
    }
}

static kw_msgq_t lf_mq;
static uint32_t lf_mq_buf[4];
static kw_evt_t lf_evt;
static kw_queue_t lf_q;
static kw_stack_t lf_stack;
static uintptr_t lf_stack_buf[4];
static kw_pipe_t lf_pipe;
static uint8_t lf_pipe_buf[32];
static kw_rwlock_t lf_rw;
static kw_cond_t lf_cond;

/* Objects nobody is waiting on.
 * 아무도 기다리지 않는 객체. */
static void lf_objects(void)
{
    static struct { void *link; } item;
    uint32_t i, v = 7, bits;
    uintptr_t w;
    uint8_t b[8] = { 0 };

    for (i = 0; i < 2000; i++) {
        kw_mutex_lock(&lf_mtx, KW_FOREVER);
        kw_mutex_lock(&lf_mtx, KW_FOREVER);         /* recursive / 재귀 잠금 */
        kw_mutex_unlock(&lf_mtx);
        kw_mutex_unlock(&lf_mtx);
        (void)kw_msgq_send(&lf_mq, &v, KW_NO_WAIT);
        (void)kw_msgq_recv(&lf_mq, &v, KW_FOREVER);
        (void)kw_evt_set(&lf_evt, 0x3);
        (void)kw_evt_wait(&lf_evt, 0x1, KW_EVT_CLEAR, KW_FOREVER, &bits);
        kw_queue_append(&lf_q, &item);
        (void)kw_queue_get(&lf_q, KW_FOREVER);
        (void)kw_stack_push(&lf_stack, 5);
        (void)kw_stack_pop(&lf_stack, &w, KW_FOREVER);
        (void)kw_pipe_write(&lf_pipe, b, 8, KW_FOREVER);
        (void)kw_pipe_read(&lf_pipe, b, 8, KW_FOREVER);
        (void)kw_rwlock_read_lock(&lf_rw, KW_FOREVER);
        (void)kw_rwlock_unlock(&lf_rw);
        (void)kw_rwlock_write_lock(&lf_rw, KW_FOREVER);
        (void)kw_rwlock_unlock(&lf_rw);
        (void)kw_cond_signal(&lf_cond);
        (void)kw_cond_broadcast(&lf_cond);
        lf_ops += 20;
    }
}

/* For contrast: something that really needs the scheduler.
 * 비교를 위해 실제로 스케줄러가 필요한 작업을 한다. */
static void lf_slow(void)
{
    uint32_t i;
    for (i = 0; i < 2000; i++) {
        kw_thread_yield();
        lf_ops++;
    }
}

static void test_lock_free_paths(void)
{
    uint32_t ops, fast, objs, slow;

    kw_sem_init(&lf_sem, 0, 10);
    kw_mutex_init(&lf_mtx);
    kw_msgq_init(&lf_mq, lf_mq_buf, sizeof(lf_mq_buf[0]), 4);
    kw_evt_init(&lf_evt);
    kw_queue_init(&lf_q);
    kw_stack_init(&lf_stack, lf_stack_buf, 4);
    kw_pipe_init(&lf_pipe, lf_pipe_buf, sizeof(lf_pipe_buf));
    kw_rwlock_init(&lf_rw);
    kw_cond_init(&lf_cond);
    CHECK(kw_pool_init(&lf_pool, lf_pool_mem, sizeof(lf_pool_mem[0]), 32) == KW_OK);
    CHECK(kw_heap_init(&lf_heap, lf_heap_mem, sizeof(lf_heap_mem)) == KW_OK);
    lf_ops = 0;
    fast = locks_for(lf_fast, &ops);
    objs = locks_for(lf_objects, &ops);
    slow = locks_for(lf_slow, &ops);
    /* Operations on objects nobody waits on should leave the kernel lock
     * alone (background ticks may take it a few times). A yield needs it.
     * 대기자가 없는 객체의 연산은 커널 잠금을 잡지 않아야 한다. 백그라운드 틱은 몇 번 잡을 수 있다. yield에는 잠금이 필요하다. */
    printf("(kernel lock: %u for 20000 basic ops, %u for 40000 object ops, %u for 2000 yields) ",
           (unsigned)fast, (unsigned)objs, (unsigned)slow);
    CHECK(fast < 2000);
    CHECK(objs < 2000);
    CHECK(slow >= 2000);
    CHECK(lf_sem.count == 0 && lf_pool.nfree == 32);
    CHECK(lf_mtx.owner == NULL && lf_mq.count == 0 && lf_q.head == NULL);
    CHECK(lf_stack.top == 0 && lf_pipe.count == 0 && lf_rw.readers == 0);
    CHECK(lf_mtx.nwait == 0 && lf_mq.nwait == 0 && lf_evt.nwait == 0 &&
          lf_q.nwait == 0 && lf_pipe.nwait == 0 && lf_rw.nwait == 0);
}

/* ---- semaphore fast paths under contention -----------------------------
 * 경합 중 세마포어의 빠른 경로 */
#define SEM_N 4
#define SEM_K 4000
static kw_sem_t hot_sem;
static volatile uint32_t hot_taken;

static void hot_giver(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 0; i < SEM_K; i++)
        while (kw_sem_give(&hot_sem) != KW_OK)
            kw_thread_sleep(1);             /* full: let takers of any priority run
                                             * 가득 찼으므로 어떤 우선순위의 수신자든 실행하게 한다 */
    kw_sem_give(&done);
}

static void hot_taker(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 0; i < SEM_K; i++) {
        if (kw_sem_take(&hot_sem, 20000) != KW_OK)
            break;                          /* a lost wake-up would end up here / 깨우기를 놓치면 여기까지 온다 */
        __atomic_add_fetch(&hot_taken, 1, __ATOMIC_SEQ_CST);
    }
    kw_sem_give(&done);
}

static void hot_poller(void *arg)
{
    kw_poll_event_t ev;
    uint32_t i;
    (void)arg;
    kw_poll_event_init(&ev, KW_POLL_SEM, &hot_sem, 0);
    for (i = 0; i < SEM_K; ) {
        if (kw_poll(&ev, 1, 20000) != KW_OK)
            break;
        if (kw_sem_take(&hot_sem, KW_NO_WAIT) == KW_OK) {
            __atomic_add_fetch(&hot_taken, 1, __ATOMIC_SEQ_CST);
            i++;
        }
    }
    kw_sem_give(&done);
}

static void test_sem_contention(void)
{
    uint32_t i;
    kw_sem_init(&hot_sem, 0, 3);
    hot_taken = 0;
    for (i = 0; i < SEM_N; i++)
        CHECK(start(hot_giver, NULL, 12, KW_AFFINITY_ANY) != NULL);
    for (i = 0; i < SEM_N - 1; i++)
        CHECK(start(hot_taker, NULL, (uint8_t)(11 + i % 3), KW_AFFINITY_ANY) != NULL);
    CHECK(start(hot_poller, NULL, 12, KW_AFFINITY_ANY) != NULL);
    for (i = 0; i < 2 * SEM_N; i++)
        CHECK(kw_sem_take(&done, 120000) == KW_OK);
    CHECK(hot_taken == SEM_N * SEM_K);      /* every token given was taken once / 제공된 토큰을 각각 한 번씩 가져갔다 */
    CHECK(hot_sem.count == 0 && hot_sem.nwait == 0);
    join_all();
}

/* ---- every object, fast and slow paths racing -------------------------
 * 모든 객체에서 빠른 경로와 느린 경로가 경합한다 */
#define OC_ROUNDS 2500
typedef struct { void *link; volatile uint32_t seen; } oc_item_t;
static oc_item_t oc_items[4][OC_ROUNDS];
static kw_fifo_t oc_fifo;
static kw_stack_t oc_stack;
static uintptr_t oc_stack_buf[3];
static kw_msgq_t oc_mq;
static uint32_t oc_mq_buf[2];
static kw_evt_t oc_evt[2];
static kw_mutex_t oc_mtx;
static volatile uint32_t oc_fifo_got, oc_stack_sum, oc_mq_sum, oc_counter, oc_locked_ok, oc_bad;

static void oc_fifo_put(void *arg)
{
    uint32_t id = (uint32_t)(uintptr_t)arg, i;
    for (i = 0; i < OC_ROUNDS; i++)
        kw_fifo_put(&oc_fifo, &oc_items[id][i]);
    kw_sem_give(&done);
}

static void oc_fifo_get(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 0; i < OC_ROUNDS; i++) {
        oc_item_t *it = (oc_item_t *)kw_fifo_get(&oc_fifo, 20000);
        if (!it || __atomic_add_fetch(&it->seen, 1, __ATOMIC_SEQ_CST) != 1)
            oc_bad = 1;                     /* lost, or delivered twice / 유실됐거나 두 번 전달됐다 */
        else
            __atomic_add_fetch(&oc_fifo_got, 1, __ATOMIC_SEQ_CST);
    }
    kw_sem_give(&done);
}

static void oc_stack_push(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 1; i <= OC_ROUNDS; i++)
        while (kw_stack_push(&oc_stack, i) != KW_OK)
            kw_thread_sleep(1);             /* full / 가득 참 */
    kw_sem_give(&done);
}

static void oc_stack_pop(void *arg)
{
    uint32_t i, sum = 0;
    uintptr_t v;
    (void)arg;
    for (i = 0; i < OC_ROUNDS; i++) {
        if (kw_stack_pop(&oc_stack, &v, 20000) != KW_OK) {
            oc_bad = 1;
            break;
        }
        sum += (uint32_t)v;
    }
    __atomic_add_fetch(&oc_stack_sum, sum, __ATOMIC_SEQ_CST);
    kw_sem_give(&done);
}

static void oc_mq_send(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 1; i <= OC_ROUNDS; i++)
        /* A short timeout mixes give-ups into the blocking sends.
         * 제한 시간을 짧게 잡아 블로킹 송신 중 일부가 포기하게 한다. */
        while (kw_msgq_send(&oc_mq, &i, 2) != KW_OK) { }
    kw_sem_give(&done);
}

static void oc_mq_recv(void *arg)
{
    uint32_t i, v, sum = 0;
    (void)arg;
    for (i = 0; i < OC_ROUNDS; i++) {
        while (kw_msgq_recv(&oc_mq, &v, 2) != KW_OK) { }
        sum += v;
    }
    __atomic_add_fetch(&oc_mq_sum, sum, __ATOMIC_SEQ_CST);
    kw_sem_give(&done);
}

/* Two threads hand a turn back and forth through event flags.
 * 두 스레드가 이벤트 플래그로 차례를 주고받는다. */
static void oc_evt_player(void *arg)
{
    uint32_t me = (uint32_t)(uintptr_t)arg, i, got;
    for (i = 0; i < OC_ROUNDS; i++) {
        if (kw_evt_wait(&oc_evt[me], 1, KW_EVT_CLEAR, 20000, &got) != KW_OK) {
            oc_bad = 1;                     /* a lost wake-up ends up here / 깨우기를 놓치면 여기까지 온다 */
            break;
        }
        kw_evt_set(&oc_evt[!me], 1);
    }
    kw_sem_give(&done);
}

static void oc_mutex_user(void *arg)
{
    uint32_t seed = (uint32_t)(uintptr_t)arg * 7919u, i;
    for (i = 0; i < OC_ROUNDS; i++) {
        uint32_t r = (seed = seed * 1103515245u + 12345u) >> 16;
        uint32_t timeout = (r & 3) == 0 ? KW_NO_WAIT : (r & 3) == 1 ? 1u : KW_FOREVER;
        if (kw_mutex_lock(&oc_mtx, timeout) != KW_OK)
            continue;                       /* gave up: fine / 포기해도 괜찮다 */
        {
            uint32_t v = oc_counter;
            if ((r & 0x3F) == 0)
                kw_thread_yield();          /* hold it across a switch / 전환하는 동안에도 잡고 있다 */
            oc_counter = v + 1;
        }
        __atomic_add_fetch(&oc_locked_ok, 1, __ATOMIC_SEQ_CST);
        if (kw_mutex_unlock(&oc_mtx) != KW_OK)
            oc_bad = 1;
    }
    kw_sem_give(&done);
}

static void test_object_contention(void)
{
    uint32_t i, n = 0, first = nthr;

    memset(oc_items, 0, sizeof(oc_items));
    kw_fifo_init(&oc_fifo);
    kw_stack_init(&oc_stack, oc_stack_buf, 3);
    kw_msgq_init(&oc_mq, oc_mq_buf, sizeof(oc_mq_buf[0]), 2);
    kw_evt_init(&oc_evt[0]);
    kw_evt_init(&oc_evt[1]);
    kw_mutex_init(&oc_mtx);
    oc_fifo_got = oc_stack_sum = oc_mq_sum = oc_counter = oc_locked_ok = oc_bad = 0;

    for (i = 0; i < 4; i++) {
        CHECK(start(oc_fifo_put, (void *)(uintptr_t)i, 12, KW_AFFINITY_ANY) != NULL);
        CHECK(start(oc_fifo_get, NULL, (uint8_t)(11 + i % 3), KW_AFFINITY_ANY) != NULL);
        n += 2;
    }
    for (i = 0; i < 2; i++) {
        CHECK(start(oc_stack_push, NULL, 12, KW_AFFINITY_ANY) != NULL);
        CHECK(start(oc_stack_pop, NULL, 12, KW_AFFINITY_ANY) != NULL);
        CHECK(start(oc_mq_send, NULL, 12, KW_AFFINITY_ANY) != NULL);
        CHECK(start(oc_mq_recv, NULL, (uint8_t)(11 + i), KW_AFFINITY_ANY) != NULL);
        CHECK(start(oc_evt_player, (void *)(uintptr_t)i, 12, KW_AFFINITY_ANY) != NULL);
        n += 5;
    }
    for (i = 0; i < 6; i++) {
        CHECK(start(oc_mutex_user, (void *)(uintptr_t)(i + 1), (uint8_t)(10 + i % 4),
                    KW_AFFINITY_ANY) != NULL);
        n++;
    }
    kw_evt_set(&oc_evt[0], 1);              /* serve / 처리한다 */
    for (i = 0; i < n; i++)
        CHECK(kw_sem_take(&done, 120000) == KW_OK);

    CHECK(oc_bad == 0);
    CHECK(oc_fifo_got == 4 * OC_ROUNDS && kw_queue_is_empty(&oc_fifo));
    CHECK(oc_stack_sum == 2u * (OC_ROUNDS * (OC_ROUNDS + 1u) / 2u) && oc_stack.top == 0);
    CHECK(oc_mq_sum == 2u * (OC_ROUNDS * (OC_ROUNDS + 1u) / 2u) && oc_mq.count == 0);
    CHECK(oc_counter == oc_locked_ok && oc_locked_ok > 0);  /* mutual exclusion held / 상호 배제가 지켜졌다 */
    /* Nothing left behind: no owner, no waiter counts, no stuck boost.
     * 소유자, 대기자 수, 해제되지 않은 우선순위 상승이 모두 남지 않는다. */
    CHECK(oc_mtx.owner == NULL && oc_mtx.nwait == 0 && !oc_mtx.linked);
    CHECK(oc_fifo.nwait == 0 && oc_stack.nwait == 0 && oc_mq.nwait == 0);
    CHECK(oc_evt[0].nwait == 0 && oc_evt[1].nwait == 0);
    for (i = first; i < nthr; i++)
        CHECK(thr[i].prio == thr[i].base_prio && thr[i].owned == NULL);
    join_all();
}

/* ---- time and CPU accounting -------------------------------------------
 * 시간과 CPU 사용량 집계 */
static void test_time_accounting(void)
{
    kw_thread_info_t busy, lazy;
    kw_thread_t *b, *l;
    uint64_t t0 = kw_time_us(), t1;
    kw_tick_t k0 = kw_tick_get();

    stop = 0;
    b = start(spinner, NULL, 18, KW_AFFINITY_ANY);
    l = start(sleeper, NULL, 12, KW_AFFINITY_ANY);
    kw_thread_sleep(100);
    t1 = kw_time_us();
    CHECK(t1 > t0);                         /* moves forward / 앞으로 진행한다 */
    CHECK(kw_tick_get() - k0 >= 100);
    stop = 1;
    CHECK(kw_sem_take(&done, 20000) == KW_OK);
    CHECK(kw_sem_take(&done, 20000) == KW_OK);
    kw_thread_get_info(b, &busy);
    kw_thread_get_info(l, &lazy);
    /* The spinner had a core to itself; the sleeper barely ran.
     * 계속 도는 스레드가 코어 하나를 독점했고 잠든 스레드는 거의 실행되지 않았다. */
    printf("(spinner %u us, sleeper %u us of %u) ", (unsigned)busy.run_us,
           (unsigned)lazy.run_us, (unsigned)(t1 - t0));
    CHECK(busy.run_us > 0);
    CHECK(lazy.run_us < busy.run_us);
    join_all();
}

#if KW_CFG_TICKLESS
/* ---- tickless ----------------------------------------------------------
 * 틱리스 */
static void test_tickless(void)
{
    uint32_t far = NC - 1, before, after;
    kw_tick_t t0;

    /* Everything is quiet: this thread sleeps, so every core is idle with
     * its periodic tick stopped. The one-shot alarm must wake us on time.
     * 이 스레드가 잠들어 모든 코어가 주기적 틱을 멈추고 유휴 상태가 된다. 일회성 알람이 제때 깨워야 한다. */
    before = kw_cpus[far].idle.run_ticks;
    t0 = kw_tick_get();
    kw_thread_sleep(300);
    after = kw_cpus[far].idle.run_ticks;
    CHECK(kw_tick_get() - t0 >= 300 && kw_tick_get() - t0 < 320);
    printf("(idle core took %u of 300 ticks) ", (unsigned)(after - before));
    CHECK(after - before < 150);            /* periodic mode would take ~300 / 주기 모드라면 약 300회다 */
}

/* The tick handler asks for the kernel lock only when a time is up. A deadline farther away than half the range of 32 bits
 * does not count as one that has passed.
 * 틱 핸들러는 시간이 만료될 때만 커널 잠금을 요청한다. 32비트 범위의 절반보다 멀리 있는 기한을 이미 지난 것으로 보면 안 된다. */
static void test_tickless_far_timer(void)
{
    static kw_timer_t tm;
    uint32_t i, before, key, near, far;

    kw_timer_init(&tm, NULL, NULL);
    CHECK(kw_timer_start(&tm, 0x7FFFFF00u, 0) == KW_OK);
    key = kw_irq_lock();
    before = kw_lock_stat;
    for (i = 0; i < 2000u; i++)
        kw_tick_isr();
    near = kw_lock_stat - before;
    kw_irq_unlock(key);
    CHECK(kw_timer_start(&tm, 0xC0000000u, 0) == KW_OK);
    key = kw_irq_lock();
    before = kw_lock_stat;
    for (i = 0; i < 2000u; i++)
        kw_tick_isr();
    far = kw_lock_stat - before;
    kw_irq_unlock(key);
    CHECK(kw_timer_stop(&tm) == KW_OK);
    printf("(2000 ticks: %u locks, %u with a far timer) ", (unsigned)near, (unsigned)far);
    CHECK(far < near + 1000u);
}
#endif

/* ---- priority, affinity and turn of a thread that does not run ---------
 * 실행 중이 아닌 스레드의 우선순위, 코어 선호도, 차례 */
#define AT(x)     __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define TO(x, v)  __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
static uint32_t held, ran, first;

static void churn_owner(void *arg)
{
    (void)arg;
    (void)kw_mutex_lock(&churn_mtx, KW_FOREVER);
    TO(held, 1);
    (void)kw_sem_take(&churn_sem, KW_FOREVER);
    (void)kw_mutex_unlock(&churn_mtx);
}

static void churn_locker(void *arg)
{
    (void)arg;
    if (kw_mutex_lock(&churn_mtx, KW_FOREVER) == KW_OK)
        (void)kw_mutex_unlock(&churn_mtx);
}

/* A new priority of the application does not take away the one inherited from a waiter.
 * 애플리케이션이 새 우선순위를 지정해도 대기자에게 상속받은 우선순위는 사라지지 않는다. */
static void test_set_priority_boosted(void)
{
    kw_thread_t *o, *w;

    held = 0;
    kw_mutex_init(&churn_mtx);
    kw_sem_init(&churn_sem, 0, 0);
    o = start(churn_owner, NULL, 20, KW_AFFINITY_ANY);
    while (!AT(held))
        kw_thread_sleep(1);
    w = start(churn_locker, NULL, 2, KW_AFFINITY_ANY);
    while (kw_thread_state(w) != KW_THREAD_BLOCKED)
        kw_thread_sleep(1);
    CHECK(kw_thread_set_priority(o, 15) == KW_OK);
    CHECK(o->prio == 2 && o->base_prio == 15);
    CHECK(kw_thread_set_priority(w, 17) == KW_OK);
    CHECK(o->prio == 15);                   /* the waiter is less urgent now, and the new base counts
                                             * 이제 대기자의 우선순위가 더 낮아 새 기본값이 적용된다 */
    kw_sem_give(&churn_sem);
    join_all();
}

static void first_taker(void *arg)
{
    if (kw_sem_take(&churn_sem, KW_FOREVER) == KW_OK && !__atomic_fetch_add(&ran, 1, __ATOMIC_SEQ_CST))
        TO(first, (uint32_t)(uintptr_t)arg);
}

/* A waiter moves in the queue when its priority changes, in both directions.
 * 대기자의 우선순위가 오르거나 내리면 큐의 위치도 바뀐다. */
static void test_set_priority_waiting(void)
{
    kw_thread_t *t[3];
    uint32_t i;

    ran = first = 0;
    kw_sem_init(&churn_sem, 0, 0);
    for (i = 0; i < 3; i++) {
        t[i] = start(first_taker, (void *)(uintptr_t)(i + 1u), (uint8_t)(12 + i), KW_AFFINITY_ANY);
        while (kw_thread_state(t[i]) != KW_THREAD_BLOCKED)
            kw_thread_sleep(1);
    }
    CHECK(kw_thread_set_priority(t[2], 4) == KW_OK);        /* 3 1 2 / 순서 3 1 2 */
    CHECK(kw_thread_set_priority(t[0], 16) == KW_OK);       /* 3 2 1 / 순서 3 2 1 */
    CHECK(kw_waitq_first(&churn_sem.waitq) == t[2] && churn_sem.waitq.prev == &t[0]->node);
    kw_sem_give(&churn_sem);
    while (!AT(first))
        kw_thread_sleep(1);
    CHECK(first == 3);
    kw_sem_give(&churn_sem);
    kw_sem_give(&churn_sem);
    join_all();
}

static void hold_core(void *arg)
{
    (void)arg;
    TO(held, 1);
    /* Keep the RTOS core occupied. Only the host pthread pauses between preemption points, so a busy
     * poller on every core cannot crowd the simulated tick source out of the host CPU.
     * RTOS 코어는 계속 점유한다. 호스트 스레드만 선점 지점 사이에 잠깐 쉬어, 각 코어의 폴링이
     * 모의 틱 발생 스레드의 실행까지 막지 않게 한다. */
    while (!stop) {
        (void)kw_tick_get();
#if KW_CPU_KIND == KW_CPU_KIND_HOST
        usleep(20);
#endif
    }
}

static void mark(void *arg) { TO(*(uint32_t *)arg, 1); }

/* A ready thread behind a busy core runs as soon as it may use a free one.
 * 바쁜 코어를 기다리는 준비 상태 스레드는 빈 코어를 사용할 수 있게 되자마자 실행한다. */
static void test_affinity_ready(void)
{
    kw_thread_t *t;

    if (NC < 3)
        return;
    stop = 0;
    held = ran = 0;
    (void)kw_thread_set_affinity(NULL, KW_CORE(0));
    start(hold_core, NULL, 5, KW_CORE(1));
    while (!AT(held))
        kw_thread_sleep(1);
    t = start(mark, &ran, 9, KW_CORE(1));
    kw_thread_sleep(5);
    CHECK(!AT(ran) && kw_thread_state(t) == KW_THREAD_READY);
    CHECK(kw_thread_set_affinity(t, KW_CORE(2)) == KW_OK);
    CHECK(kw_thread_join(t, 20000) == KW_OK);
    CHECK(AT(ran) == 1);
    stop = 1;
    join_all();
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
}

static void take_once(void *arg) { (void)arg; (void)kw_sem_take(&churn_sem, KW_FOREVER); }

/* A thread that is preempted goes on before an equal one that waits: its time slice is not over. A tick that ends the slice
 * just then is no defect, hence more than one try.
 * 선점된 스레드는 시간 할당량이 남아 있어 대기 중인 같은 우선순위의 스레드보다 먼저 재개된다. 마침 틱이 할당량을 끝내는 것은
 * 결함이 아니므로 여러 번 시도한다. */
static void test_preempted_keeps_turn(void)
{
    uint32_t i, kept = 0;

    (void)kw_thread_set_affinity(NULL, KW_CORE(0));
    for (i = 0; i < 8; i++) {
        kw_thread_t *u;

        ran = 0;
        kw_sem_init(&churn_sem, 0, 0);
        u = start(take_once, NULL, 3, KW_CORE(0));
        kw_thread_sleep(2);                 /* a new slice for the runner / 실행 스레드에 새 시간 할당량을 준다 */
        start(mark, &ran, 10, KW_CORE(0));
        kw_sem_give(&churn_sem);            /* u preempts the runner and ends / u가 실행 스레드를 선점한 뒤 끝난다 */
        kept += kw_thread_state(u) == KW_ST_DEAD && !AT(ran);
        join_all();
    }
    CHECK(kept >= 4);
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
}

#if KW_CFG_TIME_SLICE_TICKS > 0
/* One thread more than cores: also the one that is alone on its core gives way at the end of its slice.
 * 스레드가 코어보다 하나 더 많다. 자기 코어를 혼자 쓰는 스레드도 시간 할당량이 끝나면 양보한다. */
static void test_slice_across_cores(void)
{
    kw_thread_t *t[17];
    uint32_t i, before[17];

    if (NC < 2 || NC > 16)
        return;
    stop = 0;
    for (i = 0; i <= NC; i++)
        t[i] = start(hold_core, NULL, 18, KW_AFFINITY_ANY);
    kw_thread_sleep(5);
    for (i = 0; i <= NC; i++)
        before[i] = AT(t[i]->switches);
    kw_thread_sleep(40u * (NC + 1u) * KW_CFG_TIME_SLICE_TICKS / 4u);
    for (i = 0; i <= NC; i++)
        CHECK(AT(t[i]->switches) - before[i] >= 4u);
    stop = 1;
    join_all();
}
#endif

/* ---- introspection -----------------------------------------------------
 * 내부 상태 조회 */
/* The tick counters do not wrap at 32 bits, neither that of a thread nor the busy time of a core.
 * 스레드의 틱 수와 코어의 사용 시간 모두 32비트 경계에서 0으로 돌아가지 않는다. */
static void test_tick_counters(void)
{
    kw_thread_info_t info;
    kw_thread_t *t;
    kw_tick_t busy;
    uint32_t core = NC - 1u, key;

    stop = 0;
    held = 0;
    (void)kw_thread_set_affinity(NULL, KW_CORE(0));
    t = start(hold_core, NULL, 18, KW_CORE(core));
    while (!AT(held))
        kw_thread_sleep(1);
    key = (uint32_t)kw_lock();
    busy = kw_cpus[core].busy_ticks;
    t->run_ticks = kw_cpus[core].busy_ticks = 0xFFFFFFFEu;
    kw_unlock((kw_key_t)key);
    kw_thread_sleep(30);
    CHECK(kw_thread_get_info(t, &info) == KW_OK);
    CHECK(info.run_ticks > 0xFFFFFFFFu && info.run_ticks < 0x100010000u);
    CHECK(kw_cpus[core].busy_ticks > 0xFFFFFFFFu);
    key = (uint32_t)kw_lock();
    kw_cpus[core].busy_ticks = busy;
    kw_unlock((kw_key_t)key);
    stop = 1;
    join_all();
    (void)kw_thread_set_affinity(NULL, KW_AFFINITY_ANY);
}

static void test_state_only(void)
{
    /* A waiter can report BLOCKED before its old core checks the stack on switch-out.
     * Only a private thread object may have an unreadable stack in this test.
     * 대기 스레드가 BLOCKED로 보인 뒤에도 원래 코어에서 전환 중 스택을 검사할 수 있다.
     * 읽을 수 없는 스택은 스케줄러에 등록하지 않은 시험 객체에만 지정한다. */
    kw_thread_t probe = {
        .state = KW_ST_BLOCKED, .cpu = KW_CPU_NONE, .waitq = &churn_sem.waitq,
        .stack_base = (uint32_t *)(uintptr_t)16, .stack_size = sizeof(stk[0])
    };
    kw_thread_t *t;

    kw_sem_init(&churn_sem, 0, 0);
    t = start(take_once, NULL, 9, KW_AFFINITY_ANY);
    while (kw_thread_state(t) != KW_THREAD_BLOCKED)
        kw_thread_sleep(1);
    CHECK(kw_thread_state(&probe) == KW_THREAD_BLOCKED);
    probe.waitq = NULL;
    CHECK(kw_thread_state(&probe) == KW_THREAD_SLEEPING);
    CHECK(kw_thread_state(t) == KW_THREAD_BLOCKED);
    kw_sem_give(&churn_sem);
    join_all();
    CHECK(kw_thread_state(t) == KW_ST_DEAD && kw_thread_state(NULL) == KW_THREAD_INACTIVE);
}

/* ---- fault reports -----------------------------------------------------
 * 폴트 보고 */
static int fault_action;
int kw_fault_hook(const kw_fault_info_t *info)     /* overrides the weak default / 약한 기본 정의를 재정의한다 */
{
    (void)info;
    return fault_action;
}

static char fault_text[600];
static uint32_t fault_len;
static void fault_putc(void *ctx, char c)
{
    (void)ctx;
    if (fault_len < sizeof(fault_text) - 1)
        fault_text[fault_len++] = c;
}

static void test_fault_report(void)
{
    static kw_thread_t fake;
    static uint32_t fake_stack[64];
    kw_fault_info_t f;
    uint32_t base = (uint32_t)(uintptr_t)fake_stack, n0 = kw_fault_count;

    memset(&fake, 0, sizeof(fake));
    fake.name = "worker";
    fake.stack_base = fake_stack;
    fake.stack_size = sizeof(fake_stack);

    /* A wild pointer in thread code, stack fine.
     * 스레드 코드의 잘못된 포인터다. 스택은 정상이다. */
    memset(&f, 0, sizeof(f));
    f.thread = &fake;
    f.vector = KW_FAULT_MEM;
    f.core = 3;
    f.from_thread = 1;
    f.frame_valid = 1;
    f.pc = 0x00001234;
    f.sp = base + 128;
    f.cfsr = (1u << 1) | (1u << 7);         /* data access violation, address valid / 데이터 접근 위반이며 주소는 유효하다 */
    f.mmfar = 0xDEAD0000;
    fault_action = KW_FAULT_KILL_THREAD;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD);
    CHECK(f.recoverable && !f.stack_overflow);
    CHECK(strcmp(kw_fault_reason(&f), "data access violation") == 0);
    fault_len = 0;
    kw_fault_print(&f, fault_putc, NULL);
    fault_text[fault_len] = 0;
    CHECK(strstr(fault_text, "MemManage: data access violation"));
    CHECK(strstr(fault_text, "thread worker  core 03"));
    CHECK(strstr(fault_text, "pc 00001234") && strstr(fault_text, "address dead0000"));
    CHECK(kw_last_fault.pc == 0x1234 && kw_fault_count == n0 + 1);

    /* Same fault inside a kernel critical section: must not be "recovered".
     * 커널 임계 구역 안에서 같은 폴트가 나면 "복구"하면 안 된다. */
    CHECK(kw_fault_handle(&f, 1) == KW_FAULT_HALT && !f.recoverable);
    /* The application asked to halt.
     * 애플리케이션이 정지를 요청했다. */
    fault_action = KW_FAULT_HALT;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_HALT && f.recoverable);

    /* Stack overflow caught by the guard: registers could not be saved.
     * 가드가 스택 오버플로를 감지했다. 레지스터를 저장할 수 없었다. */
    memset(&f, 0, sizeof(f));
    f.thread = &fake;
    f.vector = KW_FAULT_MEM;
    f.from_thread = 1;
    f.sp = base + 40;                       /* inside the guard / 가드 내부 */
    f.cfsr = (1u << 4) | (1u << 7);         /* fault while stacking / 스택에 저장하던 중 폴트 발생 */
    f.mmfar = base + 36;
    fault_action = KW_FAULT_KILL_THREAD;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD);
    CHECK(f.stack_overflow);
    CHECK(strcmp(kw_fault_reason(&f), "stack overflow") == 0);
    fault_len = 0;
    kw_fault_print(&f, fault_putc, NULL);
    fault_text[fault_len] = 0;
    CHECK(strstr(fault_text, "stack overflow") && strstr(fault_text, "registers not saved"));

    /* The guard again, met by the registers of the fault itself: sp is still some way above it, and no address is known
     * (always so on ARMv6-M).
     * 이번에는 폴트 자체의 레지스터를 저장하다 가드에 닿았다. sp는 아직 가드보다 한참 위에 있고 주소는 알 수
     * 없다(ARMv6-M에서는 항상 그렇다). */
    f.sp = base + 90;
    f.cfsr = 0;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD && f.stack_overflow);
    f.frame_valid = 1;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD && !f.stack_overflow);
    /* The record has a copy of the name, cut to fit: the thread may be gone when somebody reads it.
     * 기록에는 크기에 맞게 자른 이름의 사본이 있다. 읽을 때는 스레드가 사라졌을 수 있다. */
    fake.name = "a name that is too long";
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD);
    fake.name = "gone";
    CHECK(strcmp(kw_last_fault.name, "a name that is ") == 0 && sizeof(kw_last_fault.name) == KW_THREAD_NAME_LEN);

    /* Below a stack without a guard there may be no memory at all: a bus fault with its address, and sp not yet low. On
     * the way there the thread has run over its magic word, which must not stop the core when the thread is taken out.
     * 가드 없는 스택 아래에는 메모리가 아예 없을 수 있다. 주소가 있는 버스 폴트가 발생하고 sp는 아직 낮지 않다. 그 과정에서
     * 스레드가 매직 워드를 덮어썼어도 스레드를 제거할 때 코어가 멈추면 안 된다. */
    f.cfsr = (1u << 9) | (1u << 15);
    f.bfar = base - 32;
    f.sp = base + 128;
    f.vector = KW_FAULT_BUS;
    fake_stack[0] = 0;
    fault_action = KW_FAULT_HALT;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_HALT && f.stack_overflow && fake_stack[0] == 0);
    fault_action = KW_FAULT_KILL_THREAD;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD && f.stack_overflow);
    CHECK(fake_stack[0] == KW_STACK_MAGIC);
    f.cfsr = 1u << 9;                       /* the same without an address: only the message is poorer
                                             * 주소가 없어도 메시지의 정보가 줄어들 뿐 나머지는 같다 */
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD && !f.stack_overflow);

    /* In an interrupt handler: nothing to kill.
     * 인터럽트 핸들러 안이라 종료할 스레드가 없다. */
    memset(&f, 0, sizeof(f));
    f.thread = &fake;
    f.vector = KW_FAULT_USAGE;
    f.frame_valid = 1;
    f.cfsr = 1u << 25;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_HALT && !f.recoverable);
    CHECK(strcmp(kw_fault_reason(&f), "division by zero") == 0);
    fault_len = 0;
    kw_fault_print(&f, fault_putc, NULL);
    fault_text[fault_len] = 0;
    CHECK(strstr(fault_text, "UsageFault") && strstr(fault_text, "not recoverable"));
}

void kw_test_area_init(void) { kw_sem_init(&done, 0, 0); }

KW_TESTS_BEGIN
    KW_TEST_NAMED("test_sched_guarantee", test_guarantee)
    KW_TEST_NAMED("test_sched_locality", test_locality)
    KW_TEST_NAMED("test_sched_fair_share", test_fair_share)
    KW_TEST_NAMED("test_sched_accounting", test_queue_accounting)
    KW_TEST_NAMED("test_notify", test_notify)
    KW_TEST_NAMED("test_rwlock", test_rwlock)
    KW_TEST_NAMED("test_lock_free_paths", test_lock_free_paths)
    KW_TEST_NAMED("test_sem_contention", test_sem_contention)
    KW_TEST_NAMED("test_object_contention", test_object_contention)
    KW_TEST_NAMED("test_time_accounting", test_time_accounting)
#if KW_CFG_TICKLESS
    KW_TEST_NAMED("test_tickless", test_tickless)
    KW_TEST(test_tickless_far_timer)
#endif
    KW_TEST(test_set_priority_boosted)
    KW_TEST(test_set_priority_waiting)
    KW_TEST(test_affinity_ready)
    KW_TEST(test_preempted_keeps_turn)
#if KW_CFG_TIME_SLICE_TICKS > 0
    KW_TEST(test_slice_across_cores)
#endif
    KW_TEST(test_tick_counters)
    KW_TEST(test_state_only)
    KW_TEST_NAMED("test_fault_report", test_fault_report)
KW_TESTS_END
