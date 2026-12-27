/* Jobs of a trigger (kw/kw_trig.h), one property after the other. test_trig_model.c has the random calls.
 *
 *   test_order               first, list, others; every mode of the ISR stage; repeated jobs keep their order
 *   test_horizon             a job for 2400 frames ahead runs in exactly that frame, 2401 is refused; the same as a period
 *   test_arguments           what is refused, and that a refusal changes nothing
 *   test_limits              max_hard for each frame, repeated jobs in all of them, max_jobs
 *   test_repeated_never_fail a frame is filled up again and again: repeated jobs always get back into the line
 *   test_count               number of runs, and what the job is afterwards
 *   test_cancel              waiting, about to run, running, idle; the frame that is returned
 *   test_post_itself         other intervals from the function, instead of the period
 *   test_groups              a group that is off
 *   test_reports             a job that finds its semaphore full and its work item still in the queue
 *   test_walk                how many jobs are visited with the lock held
 *   test_from_other_core     a post and a cancel while the function runs on another core
 *   test_race                posts and cancels on some cores, frames on another: a job runs in its frame, or the caller was told
 * 트리거(kw/kw_trig.h) 작업의 속성을 하나씩 시험한다. 무작위 호출은 test_trig_model.c에 있다. test_order는 우선 작업, 목록,
 * 나머지의 순서와 ISR 단계의 모든 모드, 반복 작업의 순서 유지를 확인한다. test_horizon은 2400프레임 뒤로 정한 작업이 정확히
 * 해당 프레임에서 실행되고 2401은 거부되는지 본다. 주기도 마찬가지다. test_arguments는 거부 조건과 거부 후 상태가 그대로인지
 * 확인한다. test_limits는 프레임별 max_hard, 모든 프레임에 들어가는 반복 작업, max_jobs를 검사한다. test_repeated_never_fail은
 * 프레임을 계속 채워도 반복 작업이 항상 대기열에 다시 들어가는지 본다. test_count는 실행 횟수와 이후 작업 상태를 확인한다.
 * test_cancel은 대기, 실행 직전, 실행 중, 유휴 상태와 반환되는 프레임을 검사한다. test_post_itself는 함수가 주기 대신 다른
 * 간격을 지정하는 경우다. test_groups는 꺼진 그룹을 다룬다. test_reports는 세마포어가 가득 찼고 작업 항목이 아직 큐에 있는
 * 작업을 검사한다. test_walk는 잠금을 잡고 방문한 작업 수를 센다. test_from_other_core는 다른 코어에서 함수가 실행되는 동안
 * 등록과 취소를 시험한다. test_race는 여러 코어에서 등록과 취소를 하고 다른 코어에서 프레임을 실행한다. 작업이 해당 프레임에서
 * 실행되거나 호출자에게 결과가 알려져야 한다. */
#include "kw_test.h"
#include <kw/kw_trig.h>

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)
#define COUNT(x)  (void)__atomic_add_fetch(&(x), 1u, __ATOMIC_SEQ_CST)
#define AWAIT_TICKS 20000u
/* Looks often at first and then once per tick, and gives up so that a defect fails and does not only run into the time limit.
 * 처음에는 자주 확인하고 이후 틱마다 한 번 확인한다. 결함이 시간 초과 대신 검사 실패로 나타나도록 도중에 포기한다. */
#define AWAIT(cond) do { \
        uint32_t left_ = AWAIT_TICKS; \
        int met_; \
        while (!(met_ = (cond) ? 1 : 0) && left_-- != 0u) { \
            if (left_ > AWAIT_TICKS - 1000u) \
                kw_thread_yield(); \
            else \
                (void)kw_thread_sleep(1); \
        } \
        CHECK(met_); \
    } while (0)

extern uint32_t kw_trig_walked;
uint32_t kw_trig_walked;                /* jobs that the trigger has visited with its lock held
                                         * 트리거가 잠금을 잡은 채 방문한 작업들 */

static kw_workq_t wq;
static uint32_t wq_stack[1024];
static kw_trig_t trig;
static kw_trig_job_t job[256];

/* Which jobs have run, as text: one letter per call.
 * 실행된 작업을 호출당 한 글자로 기록한다. */
static char log_text[64];
static uint32_t log_len, misses, last_frame;
static int miss_reason;
static kw_trig_job_t *miss_job;

static void letter(const kw_trig_ctx_t *c, void *arg)
{
    last_frame = c->frame;
    if (log_len < sizeof(log_text) - 1u)
        log_text[log_len++] = (char)(uintptr_t)arg;
    log_text[log_len] = 0;
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    miss_job = c->job;
    miss_reason = reason;
    CHECK(c->job == NULL || (c->ent == &c->job->e && c->frame == kw_trig_frame(c->trig)));
    misses++;
}

static const kw_trig_cfg_t cfg = { .wq = &wq, .on_miss = on_miss, .max_hard = 8, .max_jobs = 16 };

static void fire(void)
{
    uint32_t key = kw_irq_lock();

    kw_trig_fire(&trig);
    kw_irq_unlock(key);
}

/* One frame; whether exactly these jobs have run, in this order.
 * 프레임 하나에서 이 작업들만 이 순서대로 실행됐는지 확인한다. */
static int frame_is(const char *expected)
{
    log_len = 0;
    log_text[0] = 0;
    fire();
    return strcmp(log_text, expected) == 0;
}

/* job[i] is a function that writes `name`.
 * job[i]는 `name`을 쓰는 함수다. */
static kw_trig_job_t *make(uint32_t i, char name, uint32_t flags, uint16_t period, uint16_t count)
{
    kw_trig_ent_t e = { .fn = letter, .arg = (void *)(uintptr_t)name, .mode = KW_TRIG_ISR, .flags = (uint8_t)flags };

    kw_trig_job_init(&job[i], &e, period, count);
    return &job[i];
}

static void begin(const kw_trig_cfg_t *c)
{
    misses = 0;
    CHECK(kw_trig_init(&trig, c) == KW_OK);
}

static void finish(void)
{
    CHECK(trig.n_jobs == 0u && trig.n_rep_hard == 0u && trig.head == NULL && trig.tail == NULL && trig.run[0] == NULL);
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

void kw_test_area_init(void)
{
    CHECK(kw_workq_start(&wq, "trigwq", wq_stack, sizeof(wq_stack), 5, KW_AFFINITY_ANY) == KW_OK);
}

/* ---- order -------------------------------------------------------------
 * 순서 */
static uint32_t work_runs;
static void work_fn(kw_work_t *w)
{
    (void)w;
    COUNT(work_runs);
}

static void test_order(void)
{
    static const kw_trig_ent_t ent[] = {
        { letter, (void *)'1', 0, KW_TRIG_ISR, 0, 0 }, { letter, (void *)'2', 0, KW_TRIG_ISR, 0, 0 },
    };
    static const kw_trig_set_t set = { ent, 2, 0, 0 };
    static kw_work_t work;
    static kw_sem_t sem;
    kw_trig_ent_t e = { .arg = &sem, .mode = KW_TRIG_SEM };
    uint32_t got = 0, bits = 0, i;

    begin(&cfg);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    CHECK(kw_trig_attach(&trig, make(0, 'a', 0, 1, 0), &got) == KW_OK && got == 1u);
    CHECK(kw_trig_attach(&trig, make(1, 'b', KW_TRIG_F_FIRST, 1, 0), &got) == KW_OK && got == 1u);
    CHECK(kw_trig_post(&trig, make(2, 'z', 0, 0, 0), 4, &got) == KW_OK && got == 4u);
    CHECK(kw_trig_attach(&trig, make(3, 'c', 0, 1, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(4, 'd', KW_TRIG_F_FIRST, 1, 0), NULL) == KW_OK);
    CHECK(frame_is("bd12ac"));
    CHECK(kw_trig_post(&trig, make(5, 'y', KW_TRIG_F_FIRST, 0, 0), 2, NULL) == KW_OK);      /* later than the repeated ones
         * 반복 작업보다 뒤에 */
    CHECK(frame_is("bdy12ac"));
    CHECK(kw_trig_post(&trig, make(6, 'x', 0, 0, 0), 5, NULL) == KW_OK);
    CHECK(frame_is("bd12ac"));
    CHECK(frame_is("bd12zac"));                         /* z came first / z가 먼저 왔다 */
    CHECK(kw_trig_set_swap(&trig, NULL, NULL) == 0);
    CHECK(frame_is("bdxac"));
    for (i = 0; i < 5u; i++)
        CHECK(kw_trig_cancel(&job[i], NULL) == (i != 2u ? KW_TRIG_REMOVED : KW_TRIG_IDLE));
    CHECK(frame_is(""));

    /* The modes without a function.
     * 함수가 없는 모드. */
    kw_sem_init(&sem, 0, 10);
    kw_work_init(&work, work_fn);
    kw_trig_job_init(&job[0], &e, 2, 3);
    e = (kw_trig_ent_t){ .arg = &runner_thread, .bits = 0x40000001u, .mode = KW_TRIG_NOTIFY };
    kw_trig_job_init(&job[1], &e, 0, 0);
    e = (kw_trig_ent_t){ .arg = &work, .mode = KW_TRIG_WORK };
    kw_trig_job_init(&job[2], &e, 0, 0);
    for (i = 0; i < 3u; i++)
        CHECK(kw_trig_post_in(&trig, &job[i], 1, NULL) == KW_OK);
    fire();
    CHECK(sem.count == 1u && kw_thread_notify_wait(0x40000001u, KW_NO_WAIT, &bits) == KW_OK && bits == 0x40000001u);
    AWAIT(GET(work_runs) == 1u);
    for (i = 0; i < 6u; i++)
        fire();
    CHECK(sem.count == 3u && GET(work_runs) == 1u && misses == 0u);
    finish();
}

/* ---- arguments ---------------------------------------------------------
 * 인수 */
static void test_horizon(void)
{
    uint32_t n, got = 0;

    begin(&cfg);
    for (n = 0; n < 3u; n++)
        fire();
    CHECK(kw_trig_post_in(&trig, make(0, 'a', 0, 0, 0), 2401, &got) == KW_EINVAL);
    CHECK(kw_trig_post(&trig, &job[0], 3u + 2401u, &got) == KW_EINVAL && got == 0u && trig.n_jobs == 0u);
    CHECK(kw_trig_post_in(&trig, &job[0], 2400, &got) == KW_OK && got == 2403u);
    CHECK(kw_trig_post(&trig, make(1, 'b', 0, 0, 0), 3u + 2400u, &got) == KW_OK && got == 2403u);
    CHECK(kw_trig_attach(&trig, make(2, 'c', 0, 2401, 0), NULL) == KW_EINVAL);
    CHECK(kw_trig_attach(&trig, make(2, 'c', 0, 2400, 2), &got) == KW_OK && got == 4u);
    CHECK(frame_is("c"));
    for (n = 5; n < 2403u; n++)
        CHECK(frame_is(""));
    CHECK(frame_is("ab") && last_frame == 2403u);
    CHECK(frame_is("c") && last_frame == 2404u);
    finish();
}

static void test_arguments(void)
{
    static const kw_trig_cfg_t no_queue = { .max_hard = 8, .max_jobs = 8 };
    static kw_trig_t second;
    kw_trig_ent_t e = { .fn = letter, .arg = (void *)'a', .mode = KW_TRIG_SEM + 1 };
    uint32_t got = 77;

    begin(&no_queue);
    CHECK(kw_trig_init(&second, &no_queue) == KW_OK);
    fire();
    fire();
    kw_trig_job_init(&job[0], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[0], &got) == KW_EINVAL);
    e.mode = KW_TRIG_NOTIFY;
    e.bits = 0x80000001u;
    kw_trig_job_init(&job[0], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[0], &got) == KW_EINVAL);
    e.mode = KW_TRIG_SOFT;
    kw_trig_job_init(&job[0], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[0], &got) == KW_ENOTSUP);
    e.mode = KW_TRIG_WORK;
    kw_trig_job_init(&job[0], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[0], &got) == KW_ENOTSUP);
    make(0, 'a', 0, 0, 0);
    CHECK(kw_trig_post_in(&trig, &job[0], 0, &got) == KW_EINVAL && kw_trig_post_in(&trig, &job[0], ~0u, &got) == KW_EINVAL);
    CHECK(kw_trig_post(&trig, &job[0], 2, &got) == KW_ELATE && kw_trig_post(&trig, &job[0], 1, &got) == KW_ELATE);
    CHECK(kw_trig_post(&trig, &job[0], 0, &got) == KW_ELATE && kw_trig_post(&trig, &job[0], 0u - 5u, &got) == KW_ELATE);
    CHECK(kw_trig_post(&trig, &job[0], 2u + 0x80000000u, &got) == KW_ELATE);
    CHECK(kw_trig_post(&trig, &job[0], 2u + 0x7FFFFFFFu, &got) == KW_EINVAL);
    CHECK(trig.stats.late_post == (KW_CFG_TRIG_STATS ? 5u : 0u));
    CHECK(got == 77u && trig.n_jobs == 0u && job[0].state == 0u && job[0].trig == NULL);
    CHECK(kw_trig_cancel(&job[0], &got) == KW_TRIG_IDLE && got == 77u);

    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, &job[0], &got) == KW_EBUSY && kw_trig_attach(&second, &job[0], &got) == KW_EBUSY);
    CHECK(kw_trig_destroy(&trig) == KW_EBUSY && got == 77u && second.n_jobs == 0u);
    CHECK(frame_is("a"));
    CHECK(kw_trig_attach(&second, &job[0], &got) == KW_OK && got == 1u);        /* it has run: any trigger may have it
         * 실행을 마쳤으므로 어떤 트리거든 가져갈 수 있다 */
    CHECK(kw_trig_cancel(&job[0], &got) == KW_TRIG_REMOVED && got == 1u);
    CHECK(kw_trig_destroy(&second) == KW_OK);
    finish();
}

/* ---- limits ------------------------------------------------------------
 * 한도 */
static void test_limits(void)
{
    static const kw_trig_cfg_t three = { .max_hard = 3, .max_jobs = 7 };
    uint32_t i, got = 0;

    begin(&three);
    for (i = 0; i < 3u; i++)
        CHECK(kw_trig_post(&trig, make(i, 'a', 0, 0, 0), 100, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(3, 'b', 0, 0, 0), 100, &got) == KW_ENOSPC && got == 0u);
    CHECK(kw_trig_post(&trig, make(3, 'b', KW_TRIG_F_FIRST, 0, 0), 100, &got) == KW_ENOSPC);
    CHECK(kw_trig_attach(&trig, make(4, 'c', 0, 1, 0), &got) == KW_ENOSPC);     /* would meet the three in frame 100
         * 프레임 100에서 세 작업과 겹치게 된다 */
    CHECK(kw_trig_post(&trig, make(4, 'c', 0, 7, 2), 200, &got) == KW_ENOSPC);  /* counts in every frame all the same
         * 그래도 모든 프레임에서 센다 */
    CHECK(kw_trig_post(&trig, &job[3], 99, NULL) == KW_OK && kw_trig_cancel(&job[3], NULL) == KW_TRIG_REMOVED);
    CHECK(kw_trig_cancel(&job[1], &got) == KW_TRIG_REMOVED && got == 100u);
    CHECK(kw_trig_attach(&trig, make(4, 'c', 0, 1, 0), &got) == KW_OK && got == 1u);
    CHECK(kw_trig_post(&trig, &job[1], 100, NULL) == KW_ENOSPC);
    CHECK(kw_trig_post(&trig, &job[1], 101, NULL) == KW_OK && kw_trig_post(&trig, make(5, 'd', 0, 0, 0), 101, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(6, 'e', 0, 0, 0), 101, NULL) == KW_ENOSPC);
    CHECK(kw_trig_post(&trig, &job[6], 102, NULL) == KW_OK && trig.n_jobs == 6u);
    CHECK(kw_trig_post(&trig, make(7, 'f', 0, 0, 0), 103, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(8, 'g', 0, 0, 0), 104, &got) == KW_ENOSPC && trig.n_jobs == 7u);         /* max_jobs
         * max_jobs 한도 */
    CHECK(frame_is("c") && trig.n_jobs == 7u);
    for (i = 2; i < 100u; i++)
        CHECK(frame_is("c"));
    CHECK(frame_is("aac") && trig.n_jobs == 5u);
    CHECK(frame_is("adc") && trig.n_jobs == 3u);
    for (i = 0; i < 9u; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    finish();
}

static void test_repeated_never_fail(void)
{
    static const kw_trig_cfg_t tight = { .max_hard = 5, .max_jobs = 12 };
    uint32_t i, n, full = 0, ran[3] = { 0, 0, 0 };

    begin(&tight);
    CHECK(kw_trig_attach(&trig, make(0, 'a', 0, 1, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(1, 'b', 0, 3, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(2, 'c', KW_TRIG_F_FIRST, 4, 0), NULL) == KW_OK);
    for (i = 3; i < 20u; i++)
        make(i, '.', 0, 0, 0);
    for (n = 1; n <= 240u; n++) {
        for (i = 3; i < 20u; i++)                       /* as many as go in, for the next frames
                                                         * 다음 프레임들에 들어가는 만큼 */
            full += kw_trig_post_in(&trig, &job[i], 1u + i % 5u, NULL) == KW_ENOSPC;
        log_len = 0;
        fire();
        CHECK(log_len <= 5u);
        for (i = 0; i < log_len; i++)
            if (log_text[i] != '.')
                ran[log_text[i] - 'a']++;
        CHECK(ran[0] == n && ran[1] == (n + 2u) / 3u && ran[2] == (n + 3u) / 4u);
    }
    CHECK(full > 240u);
    for (i = 0; i < 20u; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    finish();
}

static void test_count(void)
{
    uint32_t n;

    begin(&cfg);
    CHECK(kw_trig_attach(&trig, make(0, 'a', 0, 3, 4), NULL) == KW_OK);
    for (n = 1; n <= 20u; n++)
        CHECK(frame_is(n % 3u == 1u && n <= 10u ? "a" : "") && trig.n_jobs == (n < 10u ? 1u : 0u));
    CHECK(job[0].trig == NULL && job[0].count == 1u && job[0].missed == 0u);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);           /* not for ever: once / 무한 반복 없이 한 번만 */
    CHECK(frame_is("a") && trig.n_jobs == 0u && frame_is("") && frame_is("") && frame_is(""));
    CHECK(kw_trig_attach(&trig, make(0, 'b', 0, KW_CFG_TRIG_HORIZON, 1), NULL) == KW_OK);
    CHECK(frame_is("b") && trig.n_jobs == 0u);
    finish();
}

/* ---- cancel ------------------------------------------------------------
 * 취소 */
static int inner[4];
static uint32_t inner_from[4];

static void cancels(const kw_trig_ctx_t *c, void *arg)
{
    letter(c, (void *)'x');
    inner[0] = kw_trig_cancel((kw_trig_job_t *)arg, &inner_from[0]);        /* its turn comes later in this frame
         * 이 프레임 안에서 나중에 차례가 온다 */
    inner[1] = kw_trig_cancel(c->job, &inner_from[1]);
    inner[2] = kw_trig_attach(c->trig, c->job, &inner_from[2]);             /* it must not come back / 다시 돌아오면 안 된다 */
    inner[3] = kw_trig_cancel(c->job, &inner_from[3]);
}

static void posts_and_cancels(const kw_trig_ctx_t *c, void *arg)
{
    letter(c, arg);
    inner[0] = kw_trig_post_in(c->trig, c->job, 5, &inner_from[0]);
    inner[1] = kw_trig_attach(c->trig, c->job, &inner_from[1]);
    inner[2] = kw_trig_cancel(c->job, &inner_from[2]);
}

static void test_cancel(void)
{
    kw_trig_ent_t e = { .fn = cancels, .arg = &job[1], .mode = KW_TRIG_ISR };
    uint32_t from = 0, i;

    begin(&cfg);
    CHECK(kw_trig_post(&trig, make(0, 'a', 0, 0, 0), 7, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(1, 'b', 0, 2, 0), 3, NULL) == KW_OK);
    CHECK(kw_trig_cancel(&job[0], &from) == KW_TRIG_REMOVED && from == 7u);
    CHECK(frame_is("") && frame_is("") && frame_is("b"));
    CHECK(kw_trig_cancel(&job[1], &from) == KW_TRIG_REMOVED && from == 5u);     /* of a repeated one: the next run
         * 반복 작업이면 다음 실행 */
    CHECK(frame_is("") && frame_is(""));
    CHECK(kw_trig_cancel(&job[1], NULL) == KW_TRIG_IDLE);

    kw_trig_job_init(&job[0], &e, 1, 0);                    /* frame 6: three in one frame, the first takes the second out
                                                             * 프레임 6에 세 작업이 있고 첫 번째가 두 번째를 뺀다 */
    memset(inner, 0xFF, sizeof(inner));
    memset(inner_from, 0, sizeof(inner_from));
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && kw_trig_attach(&trig, make(1, 'b', 0, 1, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(2, 'c', 0, 0, 0), NULL) == KW_OK);
    CHECK(frame_is("xc"));
    CHECK(inner[0] == KW_TRIG_REMOVED && inner_from[0] == 6u && inner[1] == KW_TRIG_RUNNING && inner_from[1] == 7u);
    CHECK(inner[2] == KW_EBUSY && inner_from[2] == 0u && inner[3] == KW_TRIG_RUNNING && inner_from[3] == 7u);
    CHECK(trig.n_jobs == 0u && kw_trig_cancel(&job[0], NULL) == KW_TRIG_IDLE && kw_trig_cancel(&job[1], NULL) == KW_TRIG_IDLE);
    CHECK(frame_is(""));
    CHECK(kw_trig_attach(&trig, &job[1], NULL) == KW_OK && frame_is("b"));      /* it can be used again / 다시 사용할 수 있다 */
    CHECK(kw_trig_cancel(&job[1], NULL) == KW_TRIG_REMOVED);

    for (i = 0; i < 2u; i++) {                              /* posted again and then cancelled, once and repeated
                                                             * 일회성과 반복 작업을 다시 등록한 뒤 취소한다 */
        e = (kw_trig_ent_t){ .fn = posts_and_cancels, .arg = (void *)'p', .mode = KW_TRIG_ISR };
        kw_trig_job_init(&job[0], &e, (uint16_t)i, 0);
        CHECK(kw_trig_attach(&trig, &job[0], &from) == KW_OK && frame_is("p"));
        CHECK(inner[0] == KW_OK && inner_from[0] == from + 5u && inner[1] == KW_EBUSY);
        CHECK(inner[2] == KW_TRIG_RUNNING && inner_from[2] == from + 1u && trig.n_jobs == 0u && job[0].trig == NULL);
    }
    for (i = 0; i < 8u; i++)
        CHECK(frame_is(""));
    finish();
}

static void later_and_later(const kw_trig_ctx_t *c, void *arg)
{
    letter(c, arg);
    if (c->frame < 12u)
        CHECK(kw_trig_post_in(c->trig, c->job, c->frame + 1u, NULL) == KW_OK);
}

static void test_post_itself(void)
{
    static const kw_trig_cfg_t only_one = { .max_hard = 1, .max_jobs = 1 };
    kw_trig_ent_t e = { .fn = later_and_later, .arg = (void *)'s', .mode = KW_TRIG_ISR };
    uint32_t n;

    begin(&only_one);                                       /* its own place is enough for it / 자기 자리만 있으면 충분하다 */
    kw_trig_job_init(&job[0], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    for (n = 1; n <= 40u; n++)                              /* 1, 1 + 2, 3 + 4, 7 + 8 / 실행 시점은 1, 1 + 2, 3 + 4, 7 + 8이다 */
        CHECK(frame_is(n == 1u || n == 3u || n == 7u || n == 15u ? "s" : ""));
    finish();

    begin(&only_one);                                       /* with a period: from the last post on it repeats again
                                                             * 주기가 있으면 마지막 등록부터 다시 반복한다 */
    kw_trig_job_init(&job[0], &e, 2, 6);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    for (n = 1; n <= 40u; n++) {
        CHECK(frame_is(n == 1u || n == 3u || n == 7u || n == 15u || n == 17u || n == 19u ? "s" : ""));
        CHECK(trig.n_rep_hard == (n < 19u ? 1u : 0u) && trig.n_jobs == trig.n_rep_hard);
    }
    finish();
}

/* ---- groups, reports ---------------------------------------------------
 * 그룹과 보고 */
static void test_groups(void)
{
    static const kw_trig_set_t three = { NULL, 0, 0, 1u << 3 }, fifteen = { NULL, 0, 0, 1u << 15 };

    begin(&cfg);
    CHECK(kw_trig_set_swap(&trig, &three, NULL) == 0);
    CHECK(kw_trig_attach(&trig, make(0, 'a', KW_TRIG_F_GROUP(3), 1, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(1, 'b', KW_TRIG_F_GROUP(15) | KW_TRIG_F_FIRST, 1, 2), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(2, 'c', 0, 1, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(3, 'd', KW_TRIG_F_GROUP(15), 0, 0), NULL) == KW_OK);
    CHECK(frame_is("ac") && frame_is("ac") && trig.n_jobs == 3u);           /* d had one frame / d에는 한 프레임이 있었다 */
    CHECK(kw_trig_set_swap(&trig, &fifteen, NULL) == 0);
    CHECK(frame_is("bc") && frame_is("bc") && frame_is("c"));               /* its two runs were still there
         * 두 번의 실행이 아직 남아 있었다 */
    CHECK(kw_trig_set_swap(&trig, NULL, NULL) == 0);
    CHECK(frame_is("c") && misses == 0u && job[0].missed == 0u && job[1].missed == 0u);
    CHECK(kw_trig_set_swap(&trig, &three, NULL) == 0);
    CHECK(frame_is("ac"));
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&job[2], NULL) == KW_TRIG_REMOVED);
    finish();
}

static void test_reports(void)
{
    static kw_sem_t full;
    kw_trig_ent_t e = { .arg = &full, .mode = KW_TRIG_SEM };

    begin(&cfg);
    kw_sem_init(&full, 0, 1);
    kw_trig_job_init(&job[0], &e, 1, 3);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    fire();
    CHECK(misses == 0u);
    fire();
    CHECK(misses == 1u && miss_reason == KW_TRIG_MISS_WAKE && miss_job == &job[0]);
    fire();
    CHECK(misses == 2u);
    fire();
    CHECK(misses == 2u);
    finish();
}

/* ---- cost --------------------------------------------------------------
 * 비용 */
static uint32_t walk_of(uint32_t before) { return kw_trig_walked - before; }

static void test_walk(void)
{
    static const kw_trig_cfg_t wide = { .max_hard = 255, .max_jobs = 255 };
    uint32_t i, w, n;

    begin(&wide);
    w = kw_trig_walked;
    for (i = 0; i < 200u; i++)                              /* each behind the others / 각각 다른 것들 뒤에 둔다 */
        CHECK(kw_trig_post(&trig, make(i, '.', 0, 0, 0), 100u + 2u * i, NULL) == KW_OK);
    CHECK(walk_of(w) == 0u);
    w = kw_trig_walked;
    CHECK(kw_trig_post(&trig, make(200, '.', 0, 0, 0), 101, NULL) == KW_OK && walk_of(w) == 1u);
    w = kw_trig_walked;
    CHECK(kw_trig_post(&trig, make(201, '.', 0, 0, 0), 497, NULL) == KW_OK && walk_of(w) == 200u);  /* before the last one
         * 마지막 것 앞 */
    w = kw_trig_walked;
    CHECK(kw_trig_attach(&trig, make(202, '.', 0, 1, 0), NULL) == KW_OK && walk_of(w) == 202u);     /* repeated: everywhere
         * 반복 작업은 모든 곳에 있다 */
    CHECK(kw_trig_attach(&trig, make(203, '.', KW_TRIG_F_FIRST, 1, 0), NULL) == KW_OK);
    for (i = 204; i < 214u; i++)
        CHECK(kw_trig_attach(&trig, make(i, '.', i % 2u != 0u ? KW_TRIG_F_FIRST : 0u, 1, 0), NULL) == KW_OK);
    for (n = 0; n < 50u; n++) {                             /* 12 repeated ones, 202 far ahead: 12 to take out, none to pass
                                                             * 반복 작업 12개와 먼 미래의 작업 202개다. 12개를 빼고 건너뛸 것은
                                                             * 없다 */
        w = kw_trig_walked;
        log_len = 0;
        fire();
        CHECK(walk_of(w) == 12u && log_len == 12u);
    }
    CHECK(kw_trig_post_in(&trig, make(214, '.', 0, 0, 0), 2, NULL) == KW_OK);
    fire();
    w = kw_trig_walked;                                     /* one is in the next frame before they come back: passed once
                                                             * 다시 들어오기 전에 다음 프레임에 하나가 있어 한 번 지나친다 */
    CHECK(kw_trig_post_in(&trig, make(215, '.', 0, 0, 0), 2, NULL) == KW_OK && walk_of(w) == 13u);
    w = kw_trig_walked;
    fire();
    CHECK(walk_of(w) == 13u + 1u);
    w = kw_trig_walked;
    for (i = 0; i < 216u; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    CHECK(walk_of(w) == 0u);

    for (i = 0; i < 254u; i++)                              /* the most that there can be / 가능한 최댓값 */
        CHECK(kw_trig_post(&trig, make(i, '.', 0, 0, 0), 1000, NULL) == KW_OK);
    w = kw_trig_walked;
    CHECK(kw_trig_post(&trig, make(254, '.', KW_TRIG_F_FIRST, 0, 0), 1000, NULL) == KW_OK && walk_of(w) == 254u);
    w = kw_trig_walked;
    CHECK(kw_trig_post(&trig, make(255, '.', 0, 0, 0), 1000, NULL) == KW_ENOSPC && walk_of(w) == 0u);
    for (i = 0; i < 255u; i++)
        CHECK(kw_trig_cancel(&job[i], NULL) == KW_TRIG_REMOVED);
    finish();
}

/* ---- several cores -----------------------------------------------------
 * 여러 코어 */
static uint32_t entered, leave;

static void slow(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t n;

    (void)arg;
    PUT(entered, c->frame);
    for (n = 0; GET(leave) != c->frame && n < 2000000000u; n++)
        __asm__ volatile("");
}

#define POSTERS 3u
#define POSTS 1500u
static struct poster {
    kw_trig_job_t job;
    uint32_t runs, frame, late, in, removed, running;
} posters[POSTERS];
static kw_thread_t th[POSTERS + 1u];
static uint32_t stacks[POSTERS + 1u][1024];
static uint32_t stop, each_runs, each_frame, each_bad;

static void note(const kw_trig_ctx_t *c, void *arg)
{
    struct poster *p = (struct poster *)arg;

    PUT(p->frame, c->frame);
    COUNT(p->runs);
}

static void each(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    if (each_runs != 0u && c->frame != each_frame + 1u)
        COUNT(each_bad);
    each_frame = c->frame;
    each_runs++;
}

static void source_main(void *arg)
{
    (void)arg;
    while (GET(stop) == 0u) {
        fire();
        kw_thread_yield();
    }
}

static int past(uint32_t frame) { return (int32_t)(kw_trig_done(&trig) - frame) >= 0; }

static void poster_main(void *arg)
{
    struct poster *p = (struct poster *)arg;
    uint32_t i, k, r = (uint32_t)(p - posters) * 7919u + 1u, frame, got, from, runs = 0;
    int a;

    for (i = 0; i < POSTS && kw_test_failures == 0; i++) {
        r = r * 1103515245u + 12345u;
        frame = kw_trig_frame(&trig) + ((r >> 16) % 16u == 0u ? 0u : 1u + (r >> 20) % 2u);
        for (k = 0; k < (r >> 24); k++)                         /* so that the frame may begin before the post
                                                                 * 등록 전에 프레임이 시작될 수도 있게 한다 */
            __asm__ volatile("");
        got = ~frame;
        a = kw_trig_post(&trig, &p->job, frame, &got);
        CHECK(a == KW_OK || a == KW_ELATE);
        if (a != KW_OK) {
            CHECK((int32_t)(kw_trig_frame(&trig) - frame) >= 0 && got == ~frame);
            CHECK(kw_trig_cancel(&p->job, NULL) == KW_TRIG_IDLE);
            p->late++;
            continue;                                           /* a run that comes all the same is one too many later on
                                                                 * 그래도 실행되면 나중에 실행 횟수가 한 번 초과된다 */
        }
        CHECK(got == frame);
        from = ~frame;
        a = (r >> 17) % 4u == 0u ? kw_trig_cancel(&p->job, &from) : KW_TRIG_IDLE;
        if (a == KW_TRIG_REMOVED) {
            CHECK(from == frame);
            p->removed++;
        } else {
            if (a == KW_TRIG_RUNNING) {
                CHECK(from == frame + 1u);
                p->running++;
            }
            runs++;
            p->in++;
        }
        AWAIT(past(frame));
        CHECK(kw_trig_cancel(&p->job, NULL) == KW_TRIG_IDLE);
        CHECK(GET(p->runs) == runs);
        if (a != KW_TRIG_REMOVED)
            CHECK(GET(p->frame) == frame);
    }
}

static void one_frame_main(void *arg)
{
    (void)arg;
    fire();
}

/* The next frame runs on core 1 and stands in slow() when this returns. The simulation gives no core a tick while one of them has
 * its interrupts masked: until slow() is told to leave, the runner must not sleep and must not need another core.
 * 다음 프레임은 코어 1에서 실행되며 이 함수가 복귀할 때 slow() 안에 멈춰 있다. 시뮬레이션에서는 코어 하나가 인터럽트를
 * 마스킹하면 모든 코어에 틱을 주지 않는다. slow()에 나가라고 알릴 때까지 실행 스레드는 잠들거나 다른 코어를 필요로 하면 안
 * 된다. */
static void slow_frame(uint32_t frame)
{
    uint32_t n;

    CHECK(kw_thread_create(&th[0], "t", one_frame_main, NULL, stacks[0], sizeof(stacks[0]), 9, 1u << 1) == KW_OK);
    for (n = 0; GET(entered) != frame && n < 200000000u; n++)
        kw_thread_yield();
    CHECK(GET(entered) == frame);
}

static void test_from_other_core(void)
{
    kw_trig_ent_t e = { .fn = slow, .mode = KW_TRIG_ISR };
    uint32_t from = 0;

    if (NCORES == 1)
        return;                                             /* there the function has always returned
                                                             * 그곳에서는 함수가 항상 이미 복귀한 상태다 */
    CHECK(kw_thread_set_affinity(&runner_thread, 1u << 0) == KW_OK);
    begin(&cfg);
    kw_trig_job_init(&job[0], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    slow_frame(1);
    CHECK(kw_trig_post(&trig, &job[0], 1, NULL) == KW_ELATE);
    CHECK(kw_trig_attach(&trig, &job[0], &from) == KW_OK && from == 2u && kw_trig_attach(&trig, &job[0], NULL) == KW_EBUSY);
    PUT(leave, 1u);
    CHECK(kw_thread_join(&th[0], AWAIT_TICKS) == KW_OK && trig.head == &job[0] && trig.n_jobs == 1u);
    slow_frame(2);
    CHECK(kw_trig_cancel(&job[0], &from) == KW_TRIG_RUNNING && from == 3u);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_EBUSY && kw_trig_cancel(&job[0], NULL) == KW_TRIG_RUNNING);
    PUT(leave, 2u);
    CHECK(kw_thread_join(&th[0], AWAIT_TICKS) == KW_OK && kw_trig_cancel(&job[0], NULL) == KW_TRIG_IDLE);
    kw_trig_job_init(&job[0], &e, 1, 0);                    /* a repeated one: cancelled as well / 반복 작업도 취소된다 */
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && trig.n_rep_hard == 1u);
    slow_frame(3);
    CHECK(kw_trig_cancel(&job[0], &from) == KW_TRIG_RUNNING && from == 4u && trig.n_rep_hard == 0u);
    PUT(leave, 3u);
    CHECK(kw_thread_join(&th[0], AWAIT_TICKS) == KW_OK && kw_trig_cancel(&job[0], NULL) == KW_TRIG_IDLE);
    finish();
    CHECK(kw_thread_set_affinity(&runner_thread, KW_AFFINITY_ANY) == KW_OK);
}

static void test_race(void)
{
    kw_trig_ent_t e = { .fn = each, .mode = KW_TRIG_ISR };
    uint32_t i, sum = 0;

    begin(&cfg);
    kw_trig_job_init(&job[0], &e, 1, 0);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    for (i = 0; i < POSTERS; i++) {
        e = (kw_trig_ent_t){ .fn = note, .arg = &posters[i], .mode = KW_TRIG_ISR };
        kw_trig_job_init(&posters[i].job, &e, 0, 0);
    }
    for (i = 0; i <= POSTERS; i++)
        CHECK(kw_thread_create(&th[i], "t", i < POSTERS ? poster_main : source_main, i < POSTERS ? &posters[i] : NULL,
                               stacks[i], sizeof(stacks[i]), 10, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < POSTERS; i++) {
        CHECK(kw_thread_join(&th[i], 10u * AWAIT_TICKS) == KW_OK);
        CHECK(posters[i].in + posters[i].late + posters[i].removed == POSTS);
        CHECK(posters[i].in > 0u && posters[i].late > 0u && posters[i].removed > 0u);
        sum += posters[i].running;
    }
    PUT(stop, 1u);
    CHECK(kw_thread_join(&th[POSTERS], AWAIT_TICKS) == KW_OK);
    if (NCORES == 1)
        CHECK(sum == 0u);                                       /* a thread never meets a running function there
                                                                 * 그곳에서는 스레드가 실행 중인 함수와 마주치지 않는다 */
    CHECK(each_bad == 0u && each_runs == kw_trig_frame(&trig));
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED);
    finish();
}

KW_TESTS_BEGIN
    KW_TEST(test_order)
    KW_TEST(test_horizon)
    KW_TEST(test_arguments)
    KW_TEST(test_limits)
    KW_TEST(test_repeated_never_fail)
    KW_TEST(test_count)
    KW_TEST(test_cancel)
    KW_TEST(test_post_itself)
    KW_TEST(test_groups)
    KW_TEST(test_reports)
    KW_TEST(test_walk)
    KW_TEST(test_from_other_core)
    KW_TEST(test_race)
KW_TESTS_END
