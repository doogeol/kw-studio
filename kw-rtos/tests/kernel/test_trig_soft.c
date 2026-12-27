/* Triggers (kw/kw_trig.h): the soft stage, what happens when it is late, and the threads that wait for a frame or a job.
 * The frames start in the handler of a line, and the soft stage runs in another one, through the driver core. The simulation
 * does not nest handlers: where a frame has to start in the middle of the soft stage, a function of the stage fires itself.
 *
 *   test_order            the order of a whole frame, and that a woken thread runs behind the soft stage
 *   test_drop             the soft stage takes one frame too long, then two: who is dropped, who runs late, who is told
 *   test_drop_list        the same for the entries of the standing list
 *   test_not_begun        a frame starts before the soft stage of the one before has begun at all
 *   test_repeat_late      a repeated job does not lag behind its period, and what it loses counts as runs
 *   test_post_now         an ISR function posts SOFT work for its own frame; the limits of it
 *   test_post_refused     a repeated job that is refused another frame goes on as before
 *   test_cancel           SOFT jobs that wait or run, and one whose group is off
 *   test_swap             the soft stage uses the list of its frame
 *   test_deadline         soft_deadline and isr_budget
 *   test_stats            the numbers of kw_trig_stats_t
 *   test_two_triggers     they take turns in the order of their frames
 *   test_wait             several threads wait for one frame, and for different ones; what kw_trig_wait() returns
 *   test_job_wait         a thread waits for a function that runs on another core
 *   test_frames_anywhere  frames start wherever the soft stage does not hold the lock: nothing is lost or runs twice
 *
 * With KW_CFG_TRIG_SOFT=0 only test_no_soft and the waits are left.
 * 트리거(kw/kw_trig.h)의 소프트 단계, 이 단계가 늦을 때의 동작, 프레임이나 작업을 기다리는 스레드를 시험한다. 드라이버 코어를
 * 거쳐 한 라인의 핸들러에서 프레임을 시작하고 다른 라인에서 소프트 단계를 실행한다. 시뮬레이션은 핸들러를 중첩하지 않으므로
 * 소프트 단계 도중 프레임을 시작해야 할 때는 단계의 함수가 직접 트리거를 발생시킨다. test_order는 프레임 전체의 순서와 깨어난
 * 스레드가 소프트 단계 뒤에 실행되는지 확인한다. test_drop은 소프트 단계가 한 프레임, 두 프레임씩 늦을 때 어떤 작업이 버려지고
 * 늦게 실행되며 누구에게 통보되는지 본다. test_drop_list는 상시 목록 항목에 같은 검사를 한다. test_not_begun은 이전 프레임의
 * 소프트 단계가 시작되기도 전에 새 프레임이 시작되는 경우다. test_repeat_late는 반복 작업의 주기가 밀리지 않고 놓친 횟수도
 * 실행으로 세는지 본다. test_post_now는 ISR 함수가 자기 프레임에 SOFT 작업을 등록할 때의 한도를 검사한다. test_post_refused는
 * 다른 프레임에 등록을 거부당한 반복 작업이 기존대로 계속되는지 본다. test_cancel은 대기 중이거나 실행 중이거나 그룹이 꺼진
 * SOFT 작업을 검사한다. test_swap은 소프트 단계가 해당 프레임의 목록을 쓰는지 확인한다. test_deadline은 soft_deadline과
 * isr_budget을, test_stats는 kw_trig_stats_t의 수치를 본다. test_two_triggers는 두 트리거가 프레임 순서대로 차례를 얻는지
 * 확인한다. test_wait는 여러 스레드가 같은 프레임이나 서로 다른 프레임을 기다릴 때 kw_trig_wait()의 반환값을 확인한다.
 * test_job_wait는 다른 코어에서 실행되는 함수를 기다린다. test_frames_anywhere는 소프트 단계가 잠금을 잡지 않은 모든 지점에서
 * 프레임을 시작해 유실이나 중복 실행이 없는지 확인한다. KW_CFG_TRIG_SOFT=0이면 test_no_soft와 대기 테스트만 남는다. */
#include "kw_test.h"
#include <kw/kw_trig.h>
#include <kw/kw_arch.h>
#include "devicetree_facts.h"

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1u, __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
/* Looks once per tick, and gives up so that a defect fails and does not only run into the time limit.
 * 틱마다 한 번 확인한다. 결함이 시간 초과 대신 검사 실패로 나타나도록 도중에 포기한다. */
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_--) \
            (void)kw_thread_sleep(1); \
        CHECK(met_); \
    } while (0)

static kw_trig_t trig;
static kw_thread_t th[4];
static uint32_t stacks[4][1024];

static void start(int i, void (*fn)(void *), void *arg, uint8_t prio, uint32_t cores)
{
    CHECK(kw_thread_create(&th[i], "t", fn, arg, stacks[i], sizeof(stacks[i]), prio, cores) == KW_OK);
}

static void join(int n)
{
    while (n-- > 0)
        CHECK(kw_thread_join(&th[n], AWAIT_TICKS) == KW_OK);
}

/* ---- the source of the frames ------------------------------------------
 * 프레임 발생원 */
int kw_soc_irq(uint32_t line)
{
    if (line != KW_DT_SOURCE_IRQ)
        return 0;
    kw_trig_fire(&trig);
    return 1;
}

/* One frame, with everything that belongs to it.
 * 프레임 하나와 거기에 딸린 모든 것. */
static void frame(void)
{
    uint32_t n = kw_trig_frame(&trig) + 1u;

    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    CHECK(kw_trig_wait(&trig, n, AWAIT_TICKS) == KW_OK);
    CHECK(kw_trig_wait(&trig, kw_trig_frame(&trig), AWAIT_TICKS) == KW_OK);      /* those that its functions have started
         * 프레임의 함수들이 시작한 것 */
    CHECK(kw_trig_frame(&trig) == kw_trig_done(&trig));
}

static void begin(const kw_trig_cfg_t *cfg)
{
    CHECK(kw_trig_init(&trig, cfg) == KW_OK);
    CHECK(kw_arch_irq_enable(KW_DT_SOURCE_IRQ, KW_DT_SOURCE_IRQ_PRIO) == KW_OK);
}

static void finish(void)
{
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* ---- waiting -----------------------------------------------------------
 * 대기 */
#define WAITERS 3
static uint32_t woken, woken_bad, wait_frames[WAITERS];

static void wait_main(void *arg)
{
    uint32_t n = *(const uint32_t *)arg;

    CHECK(kw_trig_wait(&trig, n, AWAIT_TICKS) == KW_OK);
    if (kw_trig_done(&trig) != n)                       /* no frame starts before all have looked
                                                         * 모두 확인할 때까지 어떤 프레임도 시작하지 않는다 */
        COUNT(woken_bad);
    COUNT(woken);
}

static int isr_wait, isr_poll, isr_past;
static void wait_in_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    isr_wait = kw_trig_wait(c->trig, c->frame, KW_FOREVER);
    isr_poll = kw_trig_wait(c->trig, c->frame, KW_NO_WAIT);
    isr_past = kw_trig_wait(c->trig, c->frame - 1u, KW_FOREVER);
}

static void test_wait(void)
{
    static const kw_trig_cfg_t cfg = { .max_hard = 2, .max_soft = 2, .max_jobs = 4 };
    kw_trig_ent_t e = { .fn = wait_in_isr, .mode = KW_CFG_TRIG_SOFT ? KW_TRIG_SOFT : KW_TRIG_ISR };
    kw_trig_job_t j;
    uint32_t round, i, key;

    begin(&cfg);
    CHECK(kw_trig_wait(&trig, 0, KW_FOREVER) == KW_OK && kw_trig_wait(&trig, 0xFFFFFFF0u, KW_NO_WAIT) == KW_OK);
    CHECK(kw_trig_wait(&trig, 1, KW_NO_WAIT) == KW_EAGAIN && kw_trig_wait(&trig, 1, 3) == KW_ETIMEOUT);
    key = kw_irq_lock();
    CHECK(kw_trig_wait(&trig, 1, KW_FOREVER) == KW_EISR);
    kw_irq_unlock(key);
    CHECK(trig.evt.nwait == 0u);
    /* All for the same frame.
     * 모두 같은 프레임을 기다린다. */
    for (round = 1; round <= 20u; round++) {
        PUT(woken, 0u);
        for (i = 0; i < WAITERS; i++) {
            wait_frames[i] = round;
            start((int)i, wait_main, &wait_frames[i], (uint8_t)(4u + i), KW_AFFINITY_ANY);
        }
        AWAIT(GET(trig.evt.nwait) == WAITERS);
        CHECK(GET(woken) == 0u);
        frame();
        join(WAITERS);
        CHECK(GET(woken) == WAITERS && GET(woken_bad) == 0u);
    }
    /* Each for another one: the last started waits for the first of them.
     * 각자 다른 프레임을 기다린다. 마지막에 시작한 스레드가 첫 프레임을 기다린다. */
    PUT(woken, 0u);
    for (i = 0; i < WAITERS; i++) {
        wait_frames[i] = round + WAITERS - 1u - i;
        start((int)i, wait_main, &wait_frames[i], 5, KW_AFFINITY_ANY);
    }
    AWAIT(GET(trig.evt.nwait) == WAITERS);
    for (i = 1; i <= WAITERS; i++) {
        frame();
        AWAIT(GET(woken) == i);
        AWAIT(GET(trig.evt.nwait) == WAITERS - i);
    }
    join(WAITERS);
    CHECK(GET(woken_bad) == 0u);
    /* A function of a stage cannot wait for its own frame.
     * 단계의 함수는 자기 프레임을 기다릴 수 없다. */
    kw_trig_job_init(&j, &e, 0, 0);
    CHECK(kw_trig_post_in(&trig, &j, 1, NULL) == KW_OK);
    frame();
    CHECK(isr_wait == KW_EISR && isr_poll == KW_EAGAIN && isr_past == KW_OK);
    /* A wait does not outlive its time, and a thread that is ended while it waits leaves nothing behind.
     * 대기는 제한 시간을 넘지 않으며 대기 중 종료된 스레드는 흔적을 남기지 않는다. */
    wait_frames[0] = kw_trig_frame(&trig) + 1u;
    start(0, wait_main, &wait_frames[0], 5, KW_AFFINITY_ANY);
    AWAIT(GET(trig.evt.nwait) == 1u);
    CHECK(kw_thread_abort(&th[0]) == KW_OK);
    AWAIT(GET(trig.evt.nwait) == 0u);
    join(1);
    frame();
    finish();
}

/* ---- waiting for a job -------------------------------------------------
 * 작업 대기 */
static uint32_t running, let_go, job_ended, wait_results, wait_wrong;
static int in_isr[2];

static void long_fn(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t left = 2000000000u;

    (void)arg;
    in_isr[0] = kw_trig_job_wait(c->job, KW_FOREVER);
    in_isr[1] = kw_trig_job_wait(c->job, KW_NO_WAIT);
    PUT(running, 1u);
    while (GET(let_go) == 0u && --left != 0u)
        kw_arch_cpu_relax();
    CHECK(left != 0u);
    PUT(job_ended, 1u);
}

static void job_wait_main(void *arg)
{
    if (kw_trig_job_wait((kw_trig_job_t *)arg, AWAIT_TICKS) != KW_OK || GET(job_ended) != 1u)
        COUNT(wait_wrong);
    COUNT(wait_results);
}

static void test_job_wait(void)
{
    static const kw_trig_cfg_t cfg = { .max_hard = 2, .max_soft = 2, .max_jobs = 4 };
    static kw_trig_job_t j;
    uint32_t mode, period, from, other = 0;

    begin(&cfg);
    for (mode = 0; mode <= (KW_CFG_TRIG_SOFT ? 1u : 0u); mode++) {
        kw_trig_ent_t e = { .fn = long_fn, .mode = mode != 0u ? KW_TRIG_SOFT : KW_TRIG_ISR };

        for (period = 0; period < 2u; period++) {
            kw_trig_job_init(&j, &e, (uint16_t)period, 0);
            CHECK(kw_trig_job_wait(&j, KW_FOREVER) == KW_OK);                   /* idle, and posted: nothing to wait for
                 * 유휴 상태와 등록 상태에서는 기다릴 것이 없다 */
            CHECK(kw_trig_post_in(&trig, &j, 1, NULL) == KW_OK && kw_trig_job_wait(&j, KW_FOREVER) == KW_OK);
            PUT(running, 0u);
            PUT(job_ended, 0u);
            PUT(wait_results, 0u);
            PUT(let_go, NCORES <= 2);
#if NCORES > 2
            /* This thread has a core of its own beside the interrupt core and the one of the waiting threads, which are two.
             * 이 스레드는 인터럽트 코어와 대기 스레드 두 개의 코어 외에 별도 코어를 쓴다. */
            CHECK(kw_thread_set_affinity(kw_thread_self(), 1u << ((KW_CFG_IRQ_CORE + 1u) % NCORES)) == KW_OK);
            other = 1u << ((KW_CFG_IRQ_CORE + 2u) % NCORES);
            from = kw_trig_frame(&trig) + 1u;
            kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
            while (GET(running) == 0u)
                (void)kw_thread_yield();
            start(0, job_wait_main, &j, 5, other);
            start(1, job_wait_main, &j, 6, other);
            while (GET(trig.evt.nwait) != 2u)
                (void)kw_thread_yield();
            CHECK(GET(wait_results) == 0u && kw_trig_job_wait(&j, KW_NO_WAIT) == KW_EAGAIN);
            if (period != 0u)
                CHECK(kw_trig_cancel(&j, &from) == KW_TRIG_RUNNING && from == kw_trig_frame(&trig) + 1u);
            PUT(let_go, 1u);
            while (GET(wait_results) != 2u)
                (void)kw_thread_yield();
            join(2);
            CHECK(GET(wait_wrong) == 0u);
            CHECK(kw_thread_set_affinity(kw_thread_self(), KW_AFFINITY_ANY) == KW_OK);
#else
            (void)other;
            (void)job_wait_main;
            frame();
            CHECK(kw_trig_cancel(&j, &from) == (period != 0u ? KW_TRIG_REMOVED : KW_TRIG_IDLE));
#endif
            CHECK(kw_trig_job_wait(&j, KW_FOREVER) == KW_OK);
            CHECK(in_isr[0] == KW_EISR && in_isr[1] == KW_EAGAIN);
            CHECK(kw_trig_wait(&trig, kw_trig_frame(&trig), AWAIT_TICKS) == KW_OK);
            CHECK(trig.n_jobs == 0u && j.trig == NULL && j.state == 0u);
        }
    }
    finish();
}

#if KW_CFG_TRIG_SOFT
/* ---- a record of what happens ------------------------------------------
 * 발생한 일의 기록 */
struct note {
    char what;                          /* 'f' a function, 'm' a report, 't' a thread / 'f'는 함수, 'm'은 보고, 't'는 스레드다 */
    int id;                             /* the argument of the function; the reason; the thread / 함수 인수, 사유, 스레드 */
    uint32_t frame, late;
    const kw_trig_job_t *job;
    const kw_trig_ent_t *ent;
};
static struct note notes[256];
static uint32_t n_notes, nest;          /* nest: frames that the next function which may do so starts
                                         * nest는 다음에 프레임을 시작할 수 있는 함수가 시작할 프레임 수다 */

static void note(char what, int id, const kw_trig_ctx_t *c)
{
    uint32_t i = __atomic_fetch_add(&n_notes, 1u, __ATOMIC_SEQ_CST);

    if (i < sizeof(notes) / sizeof(notes[0]))
        notes[i] = (struct note){ what, id, c != NULL ? c->frame : 0u, c != NULL ? c->late : 0u, c != NULL ? c->job : NULL,
                                  c != NULL ? c->ent : NULL };
}

/* The next one of the record.
 * 기록의 다음 항목. */
static uint32_t read_at;
static int said(char what, int id, uint32_t frame_of, uint32_t late, const kw_trig_job_t *job)
{
    const struct note *n = &notes[read_at];

    if (read_at >= n_notes || n->what != what || n->id != id || n->frame != frame_of || n->late != late || n->job != job) {
        printf("  note %u of %u: %c%d frame %u late %u\n", (unsigned)read_at, (unsigned)n_notes, n->what, n->id,
               (unsigned)n->frame, (unsigned)n->late);
        return 0;
    }
    read_at++;
    return 1;
}
static int silent(void)
{
    int r = read_at == n_notes;

    if (!r)
        printf("  %u notes, %u expected\n", (unsigned)n_notes, (unsigned)read_at);
    read_at = n_notes = 0;
    return r;
}

static void on_miss(const kw_trig_ctx_t *c, int reason) { note('m', reason, c); }

static void hard(const kw_trig_ctx_t *c, void *arg) { note('f', (int)(intptr_t)arg, c); }
static void soft(const kw_trig_ctx_t *c, void *arg)
{
    CHECK(kw_is_in_isr() && kw_arch_core_id() == KW_CFG_IRQ_CORE);
    CHECK((int32_t)(kw_trig_done(c->trig) - c->frame) < 0);
    note('f', (int)(intptr_t)arg, c);
}
/* A frame starts in the middle of the function, or several: what a more urgent line does.
 * 우선순위가 높은 라인처럼 함수 도중에 프레임을 하나 이상 시작한다. */
static void soft_long(const kw_trig_ctx_t *c, void *arg)
{
    soft(c, arg);
    while (nest != 0u) {
        nest--;
        kw_trig_fire(&trig);
    }
}

#define SOFT(f, a) { .fn = (f), .arg = (void *)(a), .mode = KW_TRIG_SOFT }
#define ISR(f, a)  { .fn = (f), .arg = (void *)(a), .mode = KW_TRIG_ISR }

static void job(kw_trig_job_t *j, void (*fn)(const kw_trig_ctx_t *, void *), int id, uint8_t mode, uint32_t flags, uint16_t period,
                uint16_t count)
{
    kw_trig_ent_t e = { .fn = fn, .arg = (void *)(intptr_t)id, .mode = mode, .flags = (uint8_t)flags };

    kw_trig_job_init(j, &e, period, count);
}

static const kw_trig_cfg_t cfg_all = { .on_miss = on_miss, .max_hard = 8, .max_soft = 8, .max_jobs = 32 };

/* ---- the order of a frame ----------------------------------------------
 * 프레임의 처리 순서 */
static kw_sem_t sem;
static uint32_t frames_seen;

static void woken_main(void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 1; i <= 100u; i++) {
        CHECK(kw_sem_take(&sem, AWAIT_TICKS) == KW_OK);
        note('t', 0, NULL);
        CHECK(kw_trig_done(&trig) == i);
        PUT(frames_seen, i);
    }
}

static void test_order(void)
{
    static const kw_trig_ent_t ent[] = {
        ISR(hard, 10), { .arg = &sem, .mode = KW_TRIG_SEM }, ISR(hard, 11), SOFT(soft, 20), SOFT(soft, 21),
    };
    static const kw_trig_set_t set = { ent, 3, 2, 0 };
    static kw_trig_job_t j[4];
    uint32_t n, i;

    kw_sem_init(&sem, 0, 1);
    begin(&cfg_all);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    job(&j[0], soft, 23, KW_TRIG_SOFT, 0, 1, 0);        /* posted in another order than they run
                                                         * 실행 순서와 다른 순서로 등록했다 */
    job(&j[1], soft, 19, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 1, 0);
    job(&j[2], hard, 13, KW_TRIG_ISR, 0, 1, 0);
    job(&j[3], hard, 9, KW_TRIG_ISR, KW_TRIG_F_FIRST, 1, 0);
    for (i = 0; i < 4u; i++)
        CHECK(kw_trig_attach(&trig, &j[i], NULL) == KW_OK);
    /* More urgent than anything else, on the core of the stages: it is woken in the middle of the ISR stage.
     * 단계를 실행하는 코어에서 우선순위가 가장 높다. ISR 단계 도중 깨어난다. */
    start(0, woken_main, NULL, 1, 1u << KW_CFG_IRQ_CORE);
    for (n = 1; n <= 100u; n++) {
        frame();
        AWAIT(GET(frames_seen) == n);
        CHECK(said('f', 9, n, 0, &j[3]) && said('f', 10, n, 0, NULL) && said('f', 11, n, 0, NULL) && said('f', 13, n, 0, &j[2]));
        CHECK(said('f', 19, n, 0, &j[1]) && said('f', 20, n, 0, NULL) && said('f', 21, n, 0, NULL) && said('f', 23, n, 0, &j[0]));
        CHECK(said('t', 0, 0, 0, NULL) && silent());
    }
    join(1);
    for (i = 0; i < 4u; i++)
        CHECK(kw_trig_cancel(&j[i], NULL) == KW_TRIG_REMOVED);
    finish();
}

/* ---- the soft stage is late --------------------------------------------
 * 소프트 단계가 늦을 때 */
static void test_drop(void)
{
    static kw_trig_job_t a, b, c;
    uint32_t n;

    begin(&cfg_all);
    for (nest = 1; nest <= 2u; nest++) {
        uint32_t late = nest;

        n = kw_trig_frame(&trig) + 1u;
        job(&a, soft_long, 1, KW_TRIG_SOFT, 0, 0, 0);
        job(&b, soft, 2, KW_TRIG_SOFT, 0, 0, 0);
        job(&c, soft, 3, KW_TRIG_SOFT, KW_TRIG_F_RUN_LATE, 0, 0);
        CHECK(kw_trig_post(&trig, &a, n, NULL) == KW_OK && kw_trig_post(&trig, &b, n, NULL) == KW_OK);
        CHECK(kw_trig_post(&trig, &c, n, NULL) == KW_OK);
        frame();
        CHECK(kw_trig_frame(&trig) == n + late);
        CHECK(said('f', 1, n, 0, &a) && said('m', KW_TRIG_MISS_OVERRUN, n, 1, NULL));
        if (late == 2u)
            CHECK(said('m', KW_TRIG_MISS_OVERRUN, n + 1u, 1, NULL));
        CHECK(said('m', KW_TRIG_MISS_DROP, n, late, &b) && b.missed == 1u);
        if (late == 1u)
            CHECK(said('m', KW_TRIG_MISS_LATE, n, 1, &c) && said('f', 3, n, 1, &c) && c.missed == 0u);
        else
            CHECK(said('m', KW_TRIG_MISS_DROP, n, 2, &c) && c.missed == 1u);
        CHECK(silent() && a.missed == 0u && trig.n_jobs == 0u);
        nest = late;
    }
    nest = 0;
    finish();
}

static void test_drop_list(void)
{
    static const kw_trig_ent_t ent[] = { ISR(hard, 10), SOFT(soft_long, 20), SOFT(soft, 21), SOFT(soft, 22) };
    static const kw_trig_set_t set = { ent, 1, 3, 0 }, bare = { ent, 1, 0, 0 };
    static kw_trig_job_t a;
    uint32_t n = 1;

    begin(&cfg_all);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    /* The list is at work: its other entries are dropped one by one, and the next frame has a list of its own.
     * 목록이 처리 중이면 나머지 항목은 하나씩 버리고 다음 프레임은 자체 목록을 쓴다. */
    nest = 1;
    frame();
    CHECK(said('f', 10, n, 0, NULL) && said('f', 20, n, 0, NULL) && said('f', 10, n + 1u, 0, NULL));
    CHECK(said('m', KW_TRIG_MISS_OVERRUN, n, 1, NULL));
    CHECK(said('m', KW_TRIG_MISS_DROP, n, 1, NULL) && notes[read_at - 1u].ent == &ent[2]);
    CHECK(said('m', KW_TRIG_MISS_DROP, n, 1, NULL) && notes[read_at - 1u].ent == &ent[3]);
    CHECK(said('f', 20, n + 1u, 0, NULL) && said('f', 21, n + 1u, 0, NULL) && said('f', 22, n + 1u, 0, NULL) && silent());
    /* It has not begun, and the list of the next frame takes its place: one report, from the ISR stage of that frame.
     * 시작 전이라 다음 프레임의 목록이 대체한다. 해당 프레임의 ISR 단계에서 한 번 보고한다. */
    n = kw_trig_frame(&trig) + 1u;
    job(&a, soft_long, 1, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0, 0);
    CHECK(kw_trig_post(&trig, &a, n, NULL) == KW_OK);
    nest = 1;
    frame();
    CHECK(said('f', 10, n, 0, NULL) && said('f', 1, n, 0, &a) && said('f', 10, n + 1u, 0, NULL));
    CHECK(said('m', KW_TRIG_MISS_OVERRUN, n, 1, NULL));
    CHECK(said('m', KW_TRIG_MISS_SET, n, 1, NULL) && notes[read_at - 1u].ent == NULL);
    CHECK(said('f', 20, n + 1u, 0, NULL) && said('f', 21, n + 1u, 0, NULL) && said('f', 22, n + 1u, 0, NULL) && silent());
    /* The same, and the next frame has no SOFT entries: the report comes from the soft stage.
     * 같은 상황에서 다음 프레임에 SOFT 항목이 없으면 소프트 단계에서 보고한다. */
    n = kw_trig_frame(&trig) + 1u;
    CHECK(kw_trig_post(&trig, &a, n, NULL) == KW_OK);
    kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);           /* hold the stage back until the other list is announced
                                                         * 다른 목록이 공지될 때까지 단계를 지연시킨다 */
    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    AWAIT(kw_trig_frame(&trig) == n);
    CHECK(kw_trig_set_swap(&trig, &bare, NULL) == 1);
    nest = 1;
    CHECK(kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) == KW_OK);
    CHECK(kw_trig_wait(&trig, n + 1u, AWAIT_TICKS) == KW_OK);
    CHECK(said('f', 10, n, 0, NULL) && said('f', 1, n, 0, &a) && said('f', 10, n + 1u, 0, NULL));
    CHECK(said('m', KW_TRIG_MISS_OVERRUN, n, 1, NULL));
    CHECK(said('m', KW_TRIG_MISS_SET, n, 1, NULL) && notes[read_at - 1u].ent == NULL && silent());
    finish();
}

static void test_not_begun(void)
{
    static kw_trig_job_t a, b;
    uint32_t n;

    begin(&cfg_all);
    n = kw_trig_frame(&trig) + 1u;
    job(&a, soft, 1, KW_TRIG_SOFT, 0, 0, 0);
    job(&b, soft, 2, KW_TRIG_SOFT, KW_TRIG_F_RUN_LATE, 0, 0);
    CHECK(kw_trig_post(&trig, &a, n, NULL) == KW_OK && kw_trig_post(&trig, &b, n, NULL) == KW_OK);
    kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);
    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    AWAIT(kw_trig_frame(&trig) == n);
    kw_arch_irq_pend(KW_DT_SOURCE_IRQ);
    AWAIT(kw_trig_frame(&trig) == n + 1u);
    CHECK(kw_trig_done(&trig) == n - 1u);
    CHECK(kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) == KW_OK);
    CHECK(kw_trig_wait(&trig, n + 1u, AWAIT_TICKS) == KW_OK);
    CHECK(said('m', KW_TRIG_MISS_OVERRUN, n, 1, NULL) && said('m', KW_TRIG_MISS_DROP, n, 1, &a));
    CHECK(said('m', KW_TRIG_MISS_LATE, n, 1, &b) && said('f', 2, n, 1, &b) && silent());
#if KW_CFG_TRIG_STATS
    CHECK(trig.stats.overrun == 1u && trig.stats.dropped == 1u);
#endif
    finish();
}

static void test_repeat_late(void)
{
    static kw_trig_job_t a, each, third, five;
    uint32_t n;

    begin(&cfg_all);
    job(&a, soft_long, 1, KW_TRIG_SOFT, 0, 0, 0);
    job(&each, soft, 2, KW_TRIG_SOFT, 0, 1, 0);
    job(&third, soft, 3, KW_TRIG_SOFT, KW_TRIG_F_RUN_LATE, 3, 0);
    job(&five, soft, 5, KW_TRIG_SOFT, 0, 1, 5);
    CHECK(kw_trig_post(&trig, &a, 1, NULL) == KW_OK && kw_trig_post(&trig, &each, 1, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, &third, 1, NULL) == KW_OK && kw_trig_post(&trig, &five, 1, NULL) == KW_OK);
    nest = 1;
    frame();                                            /* 1 and 2 / 1과 2 */
    CHECK(said('f', 1, 1, 0, &a) && said('m', KW_TRIG_MISS_OVERRUN, 1, 1, NULL) && said('m', KW_TRIG_MISS_DROP, 1, 1, &each));
    CHECK(said('m', KW_TRIG_MISS_LATE, 1, 1, &third) && said('f', 3, 1, 1, &third) && said('m', KW_TRIG_MISS_DROP, 1, 1, &five));
    CHECK(silent());
    CHECK(each.missed == 2u && each.due == 3u);         /* frame 2 had started before the job could be had again
                                                         * 작업을 다시 사용할 수 있기 전에 프레임 2가 시작됐다 */
    CHECK(third.missed == 0u && third.due == 4u);
    CHECK(five.missed == 2u && five.due == 3u && five.count == 3u);
    frame();
    CHECK(said('f', 2, 3, 0, &each) && said('f', 5, 3, 0, &five) && silent());
    frame();
    CHECK(said('f', 3, 4, 0, &third) && said('f', 2, 4, 0, &each) && said('f', 5, 4, 0, &five) && silent());
    frame();
    CHECK(said('f', 2, 5, 0, &each) && said('f', 5, 5, 0, &five) && silent() && five.trig == NULL);
    /* More frames are lost than the job has runs left.
     * 남은 실행 횟수보다 많은 프레임이 유실된다. */
    n = kw_trig_frame(&trig) + 1u;
    CHECK(kw_trig_cancel(&each, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&third, NULL) == KW_TRIG_REMOVED);
    job(&a, soft_long, 1, KW_TRIG_SOFT, 0, 1, 3);
    CHECK(kw_trig_post(&trig, &a, n, NULL) == KW_OK);
    nest = 5;
    frame();
    CHECK(said('f', 1, n, 0, &a) && a.missed == 2u && a.trig == NULL && trig.n_jobs == 0u && trig.n_rep_soft == 0u);
    read_at = n_notes;
    CHECK(silent());
    finish();
}

/* ---- SOFT work for the frame that runs ---------------------------------
 * 실행 중인 프레임의 SOFT 작업 */
static kw_trig_job_t now_job[4];
static int now_result[4], soft_result;
static uint32_t now_got[4];

static void post_now(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t i;

    (void)arg;
    for (i = 0; i < 4u; i++)
        now_result[i] = kw_trig_post(c->trig, &now_job[i], c->frame, &now_got[i]);
}
static void post_too_late(const kw_trig_ctx_t *c, void *arg)
{
    soft(c, arg);
    soft_result = kw_trig_post(c->trig, &now_job[3], c->frame, NULL);
}

static void test_post_now(void)
{
    static const kw_trig_ent_t ent[] = { ISR(post_now, 0), SOFT(post_too_late, 20) };
    static const kw_trig_set_t set = { ent, 1, 1, 0 };
    static const kw_trig_cfg_t cfg = { .on_miss = on_miss, .max_hard = 1, .max_soft = 4, .max_jobs = 8 };
    static kw_trig_job_t before, extra;
    uint32_t n, i;

    begin(&cfg);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    job(&before, soft, 30, KW_TRIG_SOFT, 0, 0, 0);
    job(&now_job[0], soft, 31, KW_TRIG_SOFT, 0, 0, 0);
    job(&now_job[1], soft, 11, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0, 0);
    job(&now_job[2], soft, 32, KW_TRIG_SOFT, 0, 2, 2);          /* goes on from there: this frame and the one after the next
                                                                 * 거기서부터 이번 프레임과 다다음 프레임에 이어진다 */
    job(&now_job[3], soft, 33, KW_TRIG_SOFT, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &before, 1, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, &now_job[0], 0, NULL) == KW_ELATE && kw_trig_post_in(&trig, &now_job[0], 0, NULL) == KW_EINVAL);
    frame();
    for (i = 0; i < 3u; i++)
        CHECK(now_result[i] == KW_OK && now_got[i] == 1u);
    CHECK(now_result[3] == KW_ENOSPC && soft_result == KW_ELATE);       /* one is in the line and three have come
         * 하나가 대기열에 있고 세 개가 도착했다 */
    CHECK(said('f', 11, 1, 0, &now_job[1]) && said('f', 20, 1, 0, NULL) && said('f', 30, 1, 0, &before));
    CHECK(said('f', 31, 1, 0, &now_job[0]) && said('f', 32, 1, 0, &now_job[2]) && silent());
    /* The second time the repeated one is in the line and takes a place in every frame.
     * 두 번째에는 반복 작업이 대기열에 있으며 모든 프레임에서 한 자리를 차지한다. */
    CHECK(kw_trig_set_swap(&trig, NULL, &n) == 0 && n == 2u);
    frame();
    CHECK(silent());
    frame();
    CHECK(said('f', 32, 3, 0, &now_job[2]) && silent() && trig.n_jobs == 0u);
    /* Not for the ISR stage.
     * ISR 단계에는 적용하지 않는다. */
    for (i = 0; i < 4u; i++)
        job(&now_job[i], hard, 9, KW_TRIG_ISR, 0, 0, 0);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    frame();
    for (i = 0; i < 4u; i++)
        CHECK(now_result[i] == KW_ELATE);
    CHECK(said('f', 20, 4, 0, NULL) && silent());
    /* The two stages have limits of their own.
     * 두 단계는 한도가 따로 있다. */
    job(&before, hard, 1, KW_TRIG_ISR, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &before, 5, NULL) == KW_OK && kw_trig_post(&trig, &now_job[0], 5, NULL) == KW_ENOSPC);
    for (i = 0; i < 4u; i++) {
        job(&now_job[i], soft, 40, KW_TRIG_SOFT, 0, 0, 0);
        CHECK(kw_trig_post(&trig, &now_job[i], 5, NULL) == KW_OK);
    }
    job(&extra, soft, 40, KW_TRIG_SOFT, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &extra, 5, NULL) == KW_ENOSPC && kw_trig_post(&trig, &extra, 6, NULL) == KW_OK);
    CHECK(kw_trig_cancel(&before, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&extra, NULL) == KW_TRIG_REMOVED);
    for (i = 0; i < 4u; i++)
        CHECK(kw_trig_cancel(&now_job[i], NULL) == KW_TRIG_REMOVED);
    finish();
}

/* A repeated job runs late while another frame fills up. It is posted for that frame and refused: its repetition stays.
 * 반복 작업이 늦게 실행되는 동안 다른 프레임이 가득 찬다. 그 프레임에 등록을 요청해 거부돼도 반복은 유지된다. */
static kw_trig_job_t r_self, r_once, r_more;
static int refused[3];

static void post_refused(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    if (c->frame != 2u)
        return;
    refused[0] = kw_trig_post(c->trig, &r_once, c->frame, NULL);
    refused[1] = kw_trig_attach(c->trig, &r_more, NULL);
    refused[2] = kw_trig_post(c->trig, &r_self, c->frame, NULL);
}

static void test_post_refused(void)
{
    static const kw_trig_ent_t ent[] = { ISR(post_refused, 0) };
    static const kw_trig_set_t set = { ent, 1, 0, 0 };
    static const kw_trig_cfg_t cfg = { .on_miss = on_miss, .max_hard = 1, .max_soft = 2, .max_jobs = 8 };

    begin(&cfg);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    job(&r_self, soft_long, 1, KW_TRIG_SOFT, 0, 1, 0);
    job(&r_once, soft, 2, KW_TRIG_SOFT, 0, 0, 0);
    job(&r_more, soft, 3, KW_TRIG_SOFT, 0, 1, 0);
    CHECK(kw_trig_attach(&trig, &r_self, NULL) == KW_OK);
    nest = 1;
    frame();
    CHECK(refused[0] == KW_OK && refused[1] == KW_OK && refused[2] == KW_ENOSPC);
    CHECK(said('f', 1, 1, 0, &r_self) && said('m', KW_TRIG_MISS_OVERRUN, 1, 1, NULL) && said('f', 2, 2, 0, &r_once) && silent());
    CHECK(r_self.due == 3u && r_self.missed == 1u && trig.n_jobs == 2u && trig.n_rep_soft == 2u);
    frame();
    CHECK(said('f', 3, 3, 0, &r_more) && said('f', 1, 3, 0, &r_self) && silent());
    CHECK(kw_trig_cancel(&r_self, NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&r_more, NULL) == KW_TRIG_REMOVED);
    CHECK(trig.n_jobs == 0u && trig.n_rep_soft == 0u);
    finish();
}

/* ---- cancel and groups -------------------------------------------------
 * 취소와 그룹 */
static kw_trig_job_t victim[4];
static int cancel_result[4];
static uint32_t cancel_from[4];

/* Cancels itself while a later frame has started already, one that waits its turn, and one that is in the line.
 * 이후 프레임이 이미 시작된 상태에서 자기 자신, 차례를 기다리는 작업, 대기열에 있는 작업을 취소한다. */
static void cancel_fn(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t i;

    soft_long(c, arg);
    for (i = 0; i < 4u; i++)
        cancel_result[i] = kw_trig_cancel(&victim[i], &cancel_from[i]);
    CHECK(kw_trig_post_in(c->trig, &victim[0], 1, NULL) == KW_EBUSY);
}

static void test_cancel(void)
{
    static const kw_trig_set_t set = { NULL, 0, 0, 1u << 2 };
    static kw_trig_job_t a, b, c;
    uint32_t n = 1;

    begin(&cfg_all);
    job(&victim[0], cancel_fn, 1, KW_TRIG_SOFT, 0, 1, 0);
    job(&victim[1], soft, 2, KW_TRIG_SOFT, KW_TRIG_F_RUN_LATE, 1, 0);
    job(&victim[2], soft, 3, KW_TRIG_SOFT, 0, 0, 0);
    job(&victim[3], soft, 4, KW_TRIG_SOFT, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &victim[0], n, NULL) == KW_OK && kw_trig_post(&trig, &victim[1], n, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, &victim[2], n + 5u, NULL) == KW_OK);
    nest = 1;
    frame();
    CHECK(said('f', 1, n, 0, &victim[0]) && said('m', KW_TRIG_MISS_OVERRUN, n, 1, NULL) && silent());
    CHECK(cancel_result[0] == KW_TRIG_RUNNING && cancel_from[0] == n + 1u);
    CHECK(cancel_result[1] == KW_TRIG_REMOVED && cancel_from[1] == n);
    CHECK(cancel_result[2] == KW_TRIG_REMOVED && cancel_from[2] == n + 5u && cancel_result[3] == KW_TRIG_IDLE);
    CHECK(trig.n_jobs == 0u && trig.n_rep_soft == 0u);
    /* Only the groups of the list run. The others go on by their period; a job for one frame is gone.
     * 목록에 있는 그룹만 실행한다. 나머지는 주기에 맞춰 진행하며 한 프레임용 작업은 사라진다. */
    n = kw_trig_frame(&trig) + 1u;
    job(&a, soft, 1, KW_TRIG_SOFT, KW_TRIG_F_GROUP(1), 1, 2);
    job(&b, soft, 2, KW_TRIG_SOFT, KW_TRIG_F_GROUP(2), 1, 2);
    job(&c, soft, 3, KW_TRIG_SOFT, KW_TRIG_F_GROUP(1), 0, 0);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0 && kw_trig_post(&trig, &a, n, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, &b, n, NULL) == KW_OK && kw_trig_post(&trig, &c, n, NULL) == KW_OK);
    frame();
    CHECK(said('f', 2, n, 0, &b) && silent() && a.count == 2u && a.missed == 0u && a.due == n + 1u && c.trig == NULL);
    frame();
    CHECK(said('f', 2, n + 1u, 0, &b) && silent() && b.trig == NULL);
    CHECK(kw_trig_cancel(&a, NULL) == KW_TRIG_REMOVED);
    finish();
}

/* ---- the list of the frame ---------------------------------------------
 * 프레임의 목록 */
static const kw_trig_ent_t ent_b[] = { ISR(hard, 30), SOFT(soft, 31) };
static const kw_trig_set_t set_b = { ent_b, 1, 1, 0 };
static int swap_result;
static uint32_t swap_from;

static void swap_fn(const kw_trig_ctx_t *c, void *arg)
{
    note('f', (int)(intptr_t)arg, c);
    swap_result = kw_trig_set_swap(c->trig, &set_b, &swap_from);
}

static void test_swap(void)
{
    static const kw_trig_ent_t ent_a[] = { ISR(swap_fn, 10), SOFT(soft, 11), SOFT(swap_fn, 12), SOFT(soft, 13) };
    static const kw_trig_set_t set_a = { ent_a, 1, 3, 0 };
    uint32_t n;

    begin(&cfg_all);
    for (n = 1; n < 10u; n += 2u) {
        CHECK(kw_trig_set_swap(&trig, &set_a, NULL) == 0);
        frame();
        CHECK(swap_result == 1 && swap_from == n + 1u);
        CHECK(said('f', 10, n, 0, NULL) && said('f', 11, n, 0, NULL) && said('f', 12, n, 0, NULL) && said('f', 13, n, 0, NULL));
        CHECK(silent());
        frame();
        CHECK(said('f', 30, n + 1u, 0, NULL) && said('f', 31, n + 1u, 0, NULL) && silent());
    }
    finish();
}

/* ---- time --------------------------------------------------------------
 * 시간 */
static void busy(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t t = kw_arch_cycles_local();

    note('f', (int)(intptr_t)arg, c);
    while (kw_arch_cycles_local() - t < 3000u)          /* host microseconds / 호스트 시간(마이크로초) */
        kw_arch_cpu_relax();
}

static void test_deadline(void)
{
    static const kw_trig_ent_t ent[] = { ISR(hard, 10), SOFT(soft, 20) };
    static const kw_trig_set_t set = { ent, 1, 1, 0 };
    /* Limits that a machine which pauses the test does not reach by itself, and that a function above reaches.
     * 장비가 테스트를 잠시 멈추는 것만으로는 넘지 않지만 위 함수가 도달하는 한도다. */
    static const kw_trig_cfg_t none = { .on_miss = on_miss, .max_hard = 8, .max_soft = 8, .max_jobs = 8, .soft_deadline = 0x7FFFFFFFu,
                                        .isr_budget = 0x7FFFFFFFu },
                               tight = { .on_miss = on_miss, .max_hard = 8, .max_soft = 8, .max_jobs = 8, .soft_deadline = 2000,
                                         .isr_budget = 2000 };
    static kw_trig_job_t slow, normal, late;

    begin(&none);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    job(&slow, busy, 1, KW_TRIG_ISR, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &slow, 1, NULL) == KW_OK);
    frame();
    CHECK(said('f', 10, 1, 0, NULL) && said('f', 1, 1, 0, &slow) && said('f', 20, 1, 0, NULL) && silent());
    finish();
    begin(&tight);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    job(&normal, soft, 2, KW_TRIG_SOFT, 0, 1, 0);
    job(&late, soft, 3, KW_TRIG_SOFT, KW_TRIG_F_RUN_LATE, 0, 0);
    CHECK(kw_trig_post(&trig, &slow, 1, NULL) == KW_OK && kw_trig_post(&trig, &normal, 1, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, &late, 1, NULL) == KW_OK);
    frame();
    CHECK(said('f', 10, 1, 0, NULL) && said('f', 1, 1, 0, &slow) && said('m', KW_TRIG_MISS_BUDGET, 1, 0, NULL));
    CHECK(said('m', KW_TRIG_MISS_DEADLINE, 1, 0, NULL) && notes[read_at - 1u].ent == &ent[1]);
    CHECK(said('m', KW_TRIG_MISS_DEADLINE, 1, 0, &normal) && said('m', KW_TRIG_MISS_DEADLINE, 1, 0, &late));
    CHECK(said('f', 3, 1, 0, &late) && silent());
    CHECK(normal.missed == 1u && normal.due == 2u && late.missed == 0u);
    CHECK(kw_trig_cancel(&normal, NULL) == KW_TRIG_REMOVED);
    finish();
}

static void test_stats(void)
{
#if KW_CFG_TRIG_STATS
    static const kw_trig_ent_t ent[] = { ISR(hard, 10), SOFT(soft, 20), SOFT(soft, 21) };
    static const kw_trig_set_t set = { ent, 1, 2, 0 };
    static kw_trig_job_t a, b, c;
    uint32_t tries;
    int named = 0;

    begin(&cfg_all);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    job(&a, busy, 1, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0, 0);
    job(&b, soft_long, 2, KW_TRIG_SOFT, KW_TRIG_F_FIRST, 0, 0);
    job(&c, soft, 3, KW_TRIG_SOFT, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &a, 1, NULL) == KW_OK && kw_trig_post(&trig, &b, 1, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, &c, 1, NULL) == KW_OK);
    nest = 2;
    frame();
    CHECK(trig.stats.overrun == 2u && trig.stats.refire == 0u && trig.stats.late_post == 0u);
    CHECK(trig.stats.dropped == 5u);                    /* the lists of frames 1 and 2, and a job
                                                         * 프레임 1과 2의 목록 및 작업 하나 */
    CHECK(trig.stats.fn != NULL && trig.stats.fn_max >= 3000u);
    CHECK(trig.stats.soft_end_max >= trig.stats.fn_max);
    read_at = n_notes;
    CHECK(silent());
    job(&a, busy, 1, KW_TRIG_ISR, 0, 0, 0);
    CHECK(kw_trig_attach(&trig, &a, NULL) == KW_OK);
    frame();
    CHECK(trig.stats.isr_max >= 3000u);
    read_at = n_notes;
    CHECK(silent());
    finish();
    /* The longest function by name. The host may stop the program in a short one: several tries.
     * 가장 오래 걸린 함수를 이름으로 확인한다. 짧은 함수에서도 호스트가 프로그램을 멈출 수 있어 여러 번 시도한다. */
    for (tries = 0; tries < 20u && !named; tries++) {
        begin(&cfg_all);
        CHECK(kw_trig_attach(&trig, &a, NULL) == KW_OK && kw_trig_set_swap(&trig, &set, NULL) == 0);
        frame();
        named = trig.stats.fn == (const void *)(uintptr_t)busy;
        read_at = n_notes;
        CHECK(silent() && kw_trig_cancel(&a, NULL) == KW_TRIG_IDLE);
        finish();
    }
    CHECK(named);
#endif
}

/* ---- two triggers ------------------------------------------------------
 * 트리거 두 개 */
static kw_trig_t second;

static void other_frame(const kw_trig_ctx_t *c, void *arg)
{
    soft(c, arg);
    kw_trig_fire(&second);
    kw_trig_fire(&trig);
}

static void test_two_triggers(void)
{
    static const kw_trig_ent_t ent[] = { SOFT(soft, 20) };
    static const kw_trig_set_t set = { ent, 0, 1, 0 };
    static kw_trig_job_t a, b;

    begin(&cfg_all);
    CHECK(kw_trig_init(&second, &cfg_all) == KW_OK && kw_trig_set_swap(&second, &set, NULL) == 0);
    job(&a, other_frame, 1, KW_TRIG_SOFT, 0, 0, 0);
    job(&b, soft, 2, KW_TRIG_SOFT, 0, 0, 0);
    CHECK(kw_trig_post(&trig, &a, 1, NULL) == KW_OK && kw_trig_post(&trig, &b, 2, NULL) == KW_OK);
    frame();
    /* The first trigger has a new frame in the middle of its turn, but the frame of the second one came before.
     * 첫 트리거의 차례 도중 새 프레임이 생기지만 두 번째 트리거의 프레임이 먼저 도착했다. */
    CHECK(said('f', 1, 1, 0, &a) && said('m', KW_TRIG_MISS_OVERRUN, 1, 1, NULL) && said('f', 20, 1, 0, NULL));
    CHECK(said('f', 2, 2, 0, &b) && silent());
    CHECK(kw_trig_done(&second) == 1u && kw_trig_destroy(&second) == KW_OK);
    finish();
}

/* ---- frames at any point of the soft stage -----------------------------
 * 소프트 단계의 임의 지점에서 프레임 시작 */
#define ROUNDS 20000u
#define PER_JOB 6u
static uint32_t seed, seam_on, seams;
static struct tally {
    uint32_t last, runs, late, drops, bad;
} tally[PER_JOB + 1u];                  /* the last one: the list / 마지막 것은 목록이다 */
static uint32_t sets_lost, over;

static uint32_t rnd(uint32_t n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % n;
}

extern void kw_trig_seam(void);
void kw_trig_seam(void)
{
    if (seam_on != 0u && rnd(8) == 0u) {
        seams++;
        CHECK((int32_t)(kw_trig_done(&trig) - kw_trig_frame(&trig)) < 0);       /* a turn is at work, so something is not done
             * 한 차례가 진행 중이므로 아직 끝나지 않은 일이 있다 */
        kw_trig_fire(&trig);
    }
}

/* Frames go up, and none comes twice.
 * 프레임 번호가 증가하며 같은 번호가 두 번 나오지 않는다. */
static struct tally *tell(const kw_trig_ctx_t *c, uint32_t i)
{
    struct tally *t = &tally[i];

    if ((int32_t)(c->frame - t->last) <= 0 || (int32_t)(kw_trig_done(c->trig) - c->frame) >= 0)
        t->bad++;
    t->last = c->frame;
    return t;
}

static void tally_fn(const kw_trig_ctx_t *c, void *arg)
{
    struct tally *t = tell(c, (uint32_t)(uintptr_t)arg);

    t->runs++;
    t->late += c->late;
    if (c->late > ((c->job->e.flags & KW_TRIG_F_RUN_LATE) != 0u ? 1u : 0u))
        t->bad++;
}

static uint32_t entry_at, entry_frame;
static void tally_entry(const kw_trig_ctx_t *c, void *arg)
{
    struct tally *t = &tally[PER_JOB];
    uint32_t i = (uint32_t)(uintptr_t)arg;

    if (i == 0u)
        (void)tell(c, PER_JOB);
    else if (entry_at != i - 1u || entry_frame != c->frame)
        t->bad++;
    entry_at = i;
    entry_frame = c->frame;
    t->runs++;
}

static void tally_miss(const kw_trig_ctx_t *c, int reason)
{
    if (reason == KW_TRIG_MISS_OVERRUN)
        over++;
    else if (reason == KW_TRIG_MISS_SET)
        sets_lost++;
    else if (reason == KW_TRIG_MISS_DROP && c->job == NULL)
        tally_entry(c, c->ent->arg);                    /* the last ones of a list that had begun
                                                         * 이미 시작한 목록의 마지막 항목들 */
    else if (reason == KW_TRIG_MISS_DROP)
        tell(c, (uint32_t)(uintptr_t)c->ent->arg)->drops++;
    else
        CHECK(reason == KW_TRIG_MISS_LATE && c->job != NULL && c->late == 1u);
}

static void test_frames_anywhere(void)
{
    static const kw_trig_ent_t ent[] = { SOFT(tally_entry, 0), SOFT(tally_entry, 1), SOFT(tally_entry, 2) };
    static const kw_trig_set_t set = { ent, 0, 3, 0 };
    static const kw_trig_cfg_t cfg = { .on_miss = tally_miss, .max_soft = PER_JOB, .max_jobs = PER_JOB };
    static kw_trig_job_t j[PER_JOB];
    uint32_t i, key, frames;

    begin(&cfg);
    kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);           /* one thread does it all: the stage runs where the CPU would run it
                                                         * 스레드 하나가 모두 처리한다. CPU가 실행할 지점에서 해당 단계를
                                                         * 실행한다 */
    seed = 12345;
    memset(tally, 0, sizeof(tally));
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    for (i = 0; i < PER_JOB; i++) {
        job(&j[i], tally_fn, (int)i, KW_TRIG_SOFT, ((i & 1u) != 0u ? KW_TRIG_F_RUN_LATE : 0u) | (i < 2u ? KW_TRIG_F_FIRST : 0u), 1, 0);
        CHECK(kw_trig_attach(&trig, &j[i], NULL) == KW_OK);
    }
    seam_on = 1;
    for (i = 0; i < ROUNDS; i++) {
        key = kw_irq_lock();
        kw_trig_fire(&trig);
        kw_trig_soft_run();
        kw_irq_unlock(key);
        if (kw_trig_done(&trig) != kw_trig_frame(&trig))
            break;
    }
    seam_on = 0;
    frames = kw_trig_frame(&trig);
    CHECK(i == ROUNDS && frames == ROUNDS + seams && seams > ROUNDS && over == seams);
    CHECK((trig.stats.overrun & 0xFFFFu) == (KW_CFG_TRIG_STATS ? over & 0xFFFFu : 0u));
    for (i = 0; i < PER_JOB; i++) {
        struct tally *t = &tally[i];

        CHECK(t->bad == 0u && t->runs > ROUNDS / 4u && t->drops > 0u);
        CHECK((t->late > 0u) == ((i & 1u) != 0u));
        /* Every frame since the first is a run or is missed; the job stands in the line for the next one.
         * 첫 프레임부터 모든 프레임이 실행 또는 누락으로 집계되고 작업은 다음 프레임의 대기열에 있다. */
        CHECK(((t->runs + j[i].missed) & 0xFFFFu) == (frames & 0xFFFFu) && j[i].due == frames + 1u);
        CHECK(kw_trig_cancel(&j[i], NULL) == KW_TRIG_REMOVED);
    }
    CHECK(tally[PER_JOB].bad == 0u && sets_lost > 0u);
    CHECK(tally[PER_JOB].runs + 3u * sets_lost == 3u * frames);
    CHECK(trig.soft[0] == NULL && trig.soft_set[1].set == NULL && trig.stage == 0u);
    CHECK(kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) == KW_OK);
    finish();
}

#else
/* ---- without a soft stage ----------------------------------------------
 * 소프트 단계가 없는 구성 */
static uint32_t hard_runs;
static void count_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)c;
    (void)arg;
    hard_runs++;
}

static void test_no_soft(void)
{
    static const kw_trig_cfg_t cfg = { .max_hard = 2, .max_soft = 2, .max_jobs = 4 };
    static const kw_trig_ent_t s = { .fn = count_fn, .mode = KW_TRIG_SOFT }, h = { .fn = count_fn, .mode = KW_TRIG_ISR };
    static kw_trig_job_t j;

    begin(&cfg);
    kw_trig_job_init(&j, &s, 0, 0);
    CHECK(kw_trig_post(&trig, &j, 1, NULL) == KW_ENOTSUP && kw_trig_post_in(&trig, &j, 1, NULL) == KW_ENOTSUP);
    CHECK(kw_trig_attach(&trig, &j, NULL) == KW_ENOTSUP && j.trig == NULL && trig.n_jobs == 0u);
    kw_trig_job_init(&j, &h, 1, 3);
    CHECK(kw_trig_attach(&trig, &j, NULL) == KW_OK);
    frame();
    frame();
    frame();
    frame();
    CHECK(hard_runs == 3u && j.trig == NULL);
    finish();
}
#endif

KW_TESTS_BEGIN
#if KW_CFG_TRIG_SOFT
    KW_TEST(test_order)
    KW_TEST(test_drop)
    KW_TEST(test_drop_list)
    KW_TEST(test_not_begun)
    KW_TEST(test_repeat_late)
    KW_TEST(test_post_now)
    KW_TEST(test_post_refused)
    KW_TEST(test_cancel)
    KW_TEST(test_swap)
    KW_TEST(test_deadline)
    KW_TEST(test_stats)
    KW_TEST(test_two_triggers)
    KW_TEST(test_frames_anywhere)
#else
    KW_TEST(test_no_soft)
#endif
    KW_TEST(test_wait)
    KW_TEST(test_job_wait)
KW_TESTS_END
