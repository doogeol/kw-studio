/* Bundles of a trigger (kw/kw_trig.h): jobs, and a standing list, that start in the same frame or not at all. The random calls
 * of test_trig_model.c commit bundles, too.
 *
 *   test_order         a bundle among jobs that are posted already and others that come later; every mode
 *   test_nothing       each reason for a refusal: no job of the bundle runs, nothing is left behind, a later frame is taken
 *   test_limits        what fits exactly and what is one too many: once, repeated, both stages, max_jobs
 *   test_failed_add    kw_trig_txn_commit() refuses a bundle in which a job is missing
 *   test_running       jobs whose function runs, or which are cancelled or posted between the add and the commit
 *   test_list          a list starts together with the jobs, whose groups are those of the new list
 *   test_list_far      a list for the last frame of the horizon, and across the end of the frame numbers
 *   test_list_replaced only the last of several replacements takes place
 *   test_list_release  the memory of a list is written over as soon as it is said to be free
 *   test_list_in_force a list that has replaced the one before is not taken back by one for a later frame, and each of the
 *                      two is free when the header says so
 *   test_list_promised the list of the running frame ends with it once a caller has been told so
 *   test_soft          bundles of the soft stage, also for the frame whose ISR stage runs
 *   test_walk          how many jobs are visited with the lock held
 *   test_race          bundles on some cores, frames on another: all of a bundle runs in its frame, or nothing does
 * 트리거(kw/kw_trig.h)의 묶음은 작업과 상시 목록을 같은 프레임에 모두 시작하거나 하나도 시작하지 않는다. test_trig_model.c의
 * 무작위 호출도 묶음을 커밋한다. test_order는 먼저 등록된 작업과 나중에 들어오는 작업 사이의 묶음을 모든 모드에서 시험한다.
 * test_nothing은 각 거부 사유에 대해 묶음의 작업이 실행되거나 흔적이 남지 않고 이후 프레임에는 등록되는지 본다. test_limits는
 * 일회성 작업, 반복 작업, 두 단계, max_jobs에서 한도에 딱 맞거나 하나 넘는 경우를 검사한다. test_failed_add는 작업이 빠진
 * 묶음을 kw_trig_txn_commit()이 거부하는지 본다. test_running은 함수 실행 중인 작업과 추가 후 커밋 전에 취소되거나 등록된
 * 작업을 검사한다. test_list는 목록과 작업이 함께 시작되고 새 목록의 그룹이 작업에 적용되는지 본다. test_list_far는 허용
 * 범위의 마지막 프레임과 프레임 번호의 최댓값을 넘어가는 목록을 다룬다. test_list_replaced는 여러 교체 중 마지막 것만
 * 적용되는지 본다. test_list_release는 목록 메모리를 해제할 수 있게 되면 즉시 덮어쓴다. test_list_in_force는 이미 적용한
 * 목록을 나중 프레임용 목록이 취소하지 않고 두 목록 모두 헤더에 적힌 시점에 해제할 수 있는지 확인한다. test_list_promised는
 * 호출자에게 알린 대로 실행 중인 프레임과 함께 해당 목록 사용도 끝나는지 본다. test_soft는 ISR 단계가 실행 중인 프레임을
 * 포함해 소프트 단계 묶음을 검사한다. test_walk는 잠금 중 방문한 작업 수를 센다. test_race는 여러 코어에서 묶음을 등록하고
 * 다른 코어에서 프레임을 실행한다. 묶음 전체가 해당 프레임에서 실행되거나 하나도 실행되지 않아야 한다. */
#include "kw_test.h"
#include <kw/kw_trig.h>
#include <kw/kw_arch.h>
#if KW_CFG_TRIG_SOFT
#include "devicetree_facts.h"
#endif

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

#define FIRST KW_TRIG_F_FIRST
#define HORIZON ((uint32_t)KW_CFG_TRIG_HORIZON)

extern uint32_t kw_trig_walked;
uint32_t kw_trig_walked;                /* jobs that the trigger has visited with its lock held
                                         * 트리거가 잠금을 잡은 채 방문한 작업들 */

static kw_workq_t wq;
static uint32_t wq_stack[1024];
static kw_trig_t trig;
static kw_trig_job_t job[256];

/* What has run, as text: one letter per call.
 * 실행한 내용을 호출당 한 글자로 기록한다. */
static char log_text[64];
static uint32_t log_len;

static void letter(const kw_trig_ctx_t *c, void *arg)
{
    CHECK(c->frame == kw_trig_frame(c->trig) && (c->job == NULL || c->job->due == c->frame));
    if (log_len < sizeof(log_text) - 1u)
        log_text[log_len++] = (char)(uintptr_t)arg;
    log_text[log_len] = 0;
}

static const kw_trig_cfg_t cfg = { .wq = &wq, .max_hard = 8, .max_soft = 8, .max_jobs = 16 };

/* One frame with its soft stage. The line of that is off, so that this works on every core.
 * 소프트 단계를 포함한 한 프레임이다. 모든 코어에서 동작하도록 해당 라인은 끈다. */
static void fire(void)
{
    uint32_t key = kw_irq_lock();

    kw_trig_fire(&trig);
#if KW_CFG_TRIG_SOFT
    kw_trig_soft_run();
#endif
    kw_irq_unlock(key);
}

/* One frame; whether exactly these have run, in this order.
 * 한 프레임에서 이 항목들만 이 순서로 실행됐는지 확인한다. */
static int frame_is(const char *expected)
{
    int r;

    log_len = 0;
    log_text[0] = 0;
    fire();
    r = strcmp(log_text, expected) == 0;
    if (!r)
        printf("  frame %u: \"%s\", not \"%s\"\n", (unsigned)kw_trig_frame(&trig), log_text, expected);
    return r;
}

/* Frames in which nothing runs, up to and including `frame`.
 * `frame`까지 해당 프레임을 포함해 아무것도 실행되지 않는 프레임들. */
static int quiet_until(uint32_t frame)
{
    int r = 1;

    while (r && kw_trig_frame(&trig) != frame)
        r = frame_is("");
    return r;
}

/* job[i] is a function that writes `name`.
 * job[i]는 `name`을 쓰는 함수다. */
static kw_trig_job_t *make_in(uint8_t mode, uint32_t i, char name, uint32_t flags, uint16_t period, uint16_t count)
{
    kw_trig_ent_t e = { .fn = letter, .arg = (void *)(uintptr_t)name, .mode = mode, .flags = (uint8_t)flags };

    kw_trig_job_init(&job[i], &e, period, count);
    return &job[i];
}
static kw_trig_job_t *make(uint32_t i, char name, uint32_t flags, uint16_t period, uint16_t count)
{
    return make_in(KW_TRIG_ISR, i, name, flags, period, count);
}

static void begin(const kw_trig_cfg_t *c)
{
    CHECK(kw_trig_init(&trig, c) == KW_OK);
#if KW_CFG_TRIG_SOFT
    kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);
#endif
}

/* The line is empty, and both ways through it agree.
 * 대기열이 비어 있고 양방향 순회 결과가 같다. */
static void nothing_left(void)
{
    CHECK(trig.n_jobs == 0u && trig.n_rep_hard == 0u && trig.n_rep_soft == 0u && trig.head == NULL && trig.tail == NULL);
    CHECK(trig.hint[0] == NULL && trig.hint[1] == NULL && trig.run[0] == NULL && trig.soft[0] == NULL);
}

static void finish(void)
{
    nothing_left();
    CHECK(kw_trig_destroy(&trig) == KW_OK);
}

/* A bundle of `n` jobs that run once, job[from] and the following ones, named from `name` on.
 * job[from]부터 `n`개의 일회성 작업을 묶고 `name`부터 차례로 이름을 붙인다. */
static void bundle(kw_trig_txn_t *x, uint32_t from, uint32_t n, char name)
{
    uint32_t i;

    kw_trig_txn_begin(x, &trig);
    for (i = 0; i < n; i++)
        CHECK(kw_trig_txn_add(x, make(from + i, (char)(name + (char)i), 0, 0, 0)) == KW_OK);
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
    static const kw_trig_ent_t ent[] = { { letter, (void *)'1', 0, KW_TRIG_ISR, 0, 0 } };
    static const kw_trig_set_t set = { ent, 1, 0, 0 };
    static kw_work_t work;
    static kw_sem_t sem;
    kw_trig_ent_t e = { .arg = &sem, .mode = KW_TRIG_SEM };
    kw_trig_txn_t x;
    uint32_t got = 0, bits = 0;

    begin(&cfg);
    CHECK(kw_trig_set_swap(&trig, &set, NULL) == 0);
    /* Frame 3 has jobs of both kinds, and there are some before and behind it.
     * 프레임 3에는 두 종류의 작업이 모두 있고 앞뒤 프레임에도 작업이 있다. */
    CHECK(kw_trig_post(&trig, make(0, 'p', 0, 0, 0), 2, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(1, 'q', FIRST, 0, 0), 3, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(2, 'r', 0, 0, 0), 3, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(3, 's', FIRST, 0, 0), 4, NULL) == KW_OK);
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make(4, 'a', 0, 0, 0)) == KW_OK && kw_trig_txn_add(&x, make(5, 'b', FIRST, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make(6, 'c', 0, 2, 2)) == KW_OK && kw_trig_txn_add(&x, make(7, 'd', FIRST, 0, 0)) == KW_OK);
    CHECK(trig.n_jobs == 4u && job[4].trig == NULL);                    /* the trigger knows nothing yet
         * 트리거는 아직 아무것도 모른다 */
    CHECK(kw_trig_txn_commit(&x, 3, &got) == KW_OK && got == 3u && trig.n_jobs == 8u && trig.n_rep_hard == 1u);
    CHECK(kw_trig_post(&trig, make(8, 'y', 0, 0, 0), 3, NULL) == KW_OK);
    CHECK(kw_trig_post(&trig, make(9, 'z', FIRST, 0, 0), 3, NULL) == KW_OK);
    CHECK(frame_is("1") && frame_is("1p") && frame_is("qbdz1racy") && frame_is("s1") && frame_is("1c") && frame_is("1"));
    nothing_left();

    /* The next frame, into an empty line and behind the last job of the frame; one without and one with only first ones.
     * 다음 프레임에 빈 대기열로 넣거나 프레임 마지막 작업 뒤에 넣는다. 우선 작업이 없는 경우와 우선 작업만 있는 경우를
     * 시험한다. */
    bundle(&x, 0, 2, 'a');
    CHECK(kw_trig_txn_commit(&x, 7, NULL) == KW_OK && trig.hint[0] == &job[1] && trig.hint[1] == NULL && trig.tail == &job[1]);
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make(2, 'c', FIRST, 0, 0)) == KW_OK && kw_trig_txn_add(&x, make(3, 'd', FIRST, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_commit(&x, 7, NULL) == KW_OK && trig.hint[0] == &job[1] && trig.hint[1] == &job[3] && trig.head == &job[2]);
    CHECK(kw_trig_attach(&trig, make(4, 'e', 0, 0, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make(5, 'f', FIRST, 0, 0), NULL) == KW_OK);
    CHECK(kw_trig_cancel(&job[0], &got) == KW_TRIG_REMOVED && got == 7u);           /* one of a bundle, like any other
         * 묶음의 작업 하나도 다른 작업과 같다 */
    CHECK(frame_is("cdf1be"));

    /* Every mode of the ISR stage.
     * ISR 단계의 모든 모드. */
    kw_sem_init(&sem, 0, 1);
    kw_work_init(&work, work_fn);
    kw_trig_txn_begin(&x, &trig);
    kw_trig_job_init(&job[0], &e, 0, 0);
    e = (kw_trig_ent_t){ .arg = &work, .mode = KW_TRIG_WORK };
    kw_trig_job_init(&job[1], &e, 0, 0);
    e = (kw_trig_ent_t){ .arg = kw_thread_self(), .bits = 4, .mode = KW_TRIG_NOTIFY };
    kw_trig_job_init(&job[2], &e, 0, 0);
    CHECK(kw_trig_txn_add(&x, &job[0]) == KW_OK && kw_trig_txn_add(&x, &job[1]) == KW_OK && kw_trig_txn_add(&x, &job[2]) == KW_OK);
    CHECK(kw_trig_txn_commit(&x, 8, &got) == KW_OK && got == 8u);
    CHECK(kw_sem_take(&sem, KW_NO_WAIT) == KW_EAGAIN && frame_is("1") && kw_sem_take(&sem, KW_NO_WAIT) == KW_OK);
    CHECK(kw_thread_notify_wait(4, KW_NO_WAIT, &bits) == KW_OK && bits == 4u);
    AWAIT(GET(work_runs) == 1u);

    /* Nothing in it: only the frame is looked at.
     * 내용이 없어 프레임만 확인한다. */
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_commit(&x, 9, &got) == KW_OK && got == 9u && kw_trig_txn_commit(&x, 8, &got) == KW_ELATE && got == 9u);
    finish();
}

/* ---- refused -----------------------------------------------------------
 * 거부 사례 */
/* The bundle is refused for `frame` with r, and nothing has changed: neither the trigger, nor the jobs, nor *got.
 * `frame`에 묶음을 등록하려다 r로 거부된다. 트리거, 작업, *got 모두 바뀌지 않는다. */
static void refused(kw_trig_txn_t *x, uint32_t frame, int r)
{
    kw_trig_t before = trig;
    kw_trig_txn_t was = *x;
    uint32_t got = 77, i;

    CHECK(kw_trig_txn_commit(x, frame, &got) == r && got == 77u);
    before.stats.late_post = trig.stats.late_post;
    before.lock = trig.lock;
    CHECK(memcmp(&before, &trig, sizeof(trig)) == 0 && memcmp(&was, x, sizeof(was)) == 0);
    for (i = 0; i < 2u; i++) {
        const kw_trig_job_t *j;

        for (j = x->h[i]; j != NULL; j = j->next)
            CHECK(j->trig == NULL && j->state == 0u);
    }
}

static void test_nothing(void)
{
    kw_trig_txn_t x;
    uint32_t got = 0, i;

    begin(&cfg);
    CHECK(quiet_until(5));
    bundle(&x, 0, 3, 'a');
    refused(&x, 5, KW_ELATE);                               /* it has started / 이미 시작했다 */
    refused(&x, 0, KW_ELATE);
    refused(&x, 5u - 0x7FFFFFFFu, KW_ELATE);
    refused(&x, 5u + HORIZON + 1u, KW_EINVAL);
    CHECK(trig.stats.late_post == (KW_CFG_TRIG_STATS ? 3u : 0u));
    /* Two places are left in frame 7: none of the three gets one.
     * 프레임 7에 두 자리만 남아 세 작업 모두 들어가지 못한다. */
    for (i = 0; i < 6u; i++)
        CHECK(kw_trig_post(&trig, make(10u + i, (char)('0' + (char)i), 0, 0, 0), 7, NULL) == KW_OK);
    refused(&x, 7, KW_ENOSPC);
    CHECK(frame_is("") && frame_is("012345"));
    nothing_left();
    refused(&x, 7, KW_ELATE);
    CHECK(kw_trig_txn_commit(&x, 9, &got) == KW_OK && got == 9u);       /* the caller tries another frame
         * 호출자가 다른 프레임을 시도한다 */
    CHECK(frame_is("") && frame_is("abc") && frame_is(""));
    /* A job of a bundle that was refused or given up is free.
     * 거부됐거나 포기한 묶음의 작업은 자유롭게 쓸 수 있다. */
    bundle(&x, 0, 3, 'a');
    refused(&x, 10, KW_ELATE);
    CHECK(kw_trig_attach(&trig, &job[1], NULL) == KW_OK && kw_trig_cancel(&job[0], NULL) == KW_TRIG_IDLE);
    CHECK(frame_is("b"));
    refused(&x, 12, KW_EBUSY);                              /* but then the bundle does not hold together any more
                                                             * 그러면 묶음의 구성이 더 이상 온전하지 않다 */
    for (i = 0; i < 3u; i += 2u) {                          /* nor without its first or its last job
                                                             * 첫 작업이나 마지막 작업이 빠져도 마찬가지다 */
        bundle(&x, 0, 3, 'a');
        CHECK(kw_trig_attach(&trig, make(20, 'x', 0, 0, 0), NULL) == KW_OK && kw_trig_attach(&trig, &job[i], NULL) == KW_OK);
        CHECK(frame_is(i == 0u ? "xa" : "xc"));
        refused(&x, kw_trig_frame(&trig) + 1u, KW_EBUSY);
    }
    bundle(&x, 0, 3, 'a');
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && frame_is("a"));
    refused(&x, 15, KW_EBUSY);
    bundle(&x, 0, 3, 'a');
    CHECK(kw_trig_txn_commit(&x, 15, NULL) == KW_OK && frame_is("abc"));
    finish();
}

/* ---- limits ------------------------------------------------------------
 * 한도 */
static void limits_of(uint8_t mode, int more)
{
    static const kw_trig_cfg_t narrow = { .max_hard = 4, .max_soft = 4, .max_jobs = 12 };
    static const kw_trig_cfg_t uneven[2] = {
        { .max_hard = 4, .max_soft = 1, .max_jobs = 12 }, { .max_hard = 1, .max_soft = 4, .max_jobs = 12 },
    };
    kw_trig_txn_t x;
    uint32_t i, next = 0;

#define NEW(period) make_in(mode, next++, '.', 0, (period), 0)
#define POST(period, frame) kw_trig_post(&trig, NEW(period), (frame), NULL)
#define ADD(period) CHECK(kw_trig_txn_add(&x, NEW(period)) == KW_OK)
    begin(&narrow);
    kw_trig_txn_begin(&x, &trig);                                       /* as many as a frame may have
         * 한 프레임에 허용되는 최대 개수 */
    for (i = 0; i < 4u; i++)
        ADD(0);
    CHECK(kw_trig_txn_commit(&x, 10, NULL) == KW_OK && POST(0, 10) == KW_ENOSPC);
    ADD(0);
    refused(&x, 10, KW_ENOSPC);
    CHECK(kw_trig_txn_commit(&x, 9, NULL) == KW_OK);                    /* another frame has room / 다른 프레임에 공간이 있다 */
    ADD(1);                                                             /* a repeated one counts in frame 10, too,
         * 반복 작업은 프레임 10에도 포함해 센다 */
    refused(&x, 11, KW_ENOSPC);                                         /* wherever it starts / 어디서 시작하든 같다 */
    refused(&x, 1, KW_ENOSPC);
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED);
    CHECK(kw_trig_txn_commit(&x, 11, NULL) == KW_OK);
    ADD(0);
    refused(&x, 10, KW_ENOSPC);                                         /* 3 and the repeated one / 3개와 반복 작업 하나 */
    ADD(0);
    ADD(0);
    CHECK(kw_trig_txn_commit(&x, 12, NULL) == KW_OK && trig.n_jobs == 8u);      /* the same, and that fits
         * 같은 구성으로 이번에는 들어간다 */
    for (i = 0; i < next; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    nothing_left();

    /* Jobs that run once and repeated ones in one bundle count together, in the frame of the bundle.
     * 한 묶음의 일회성 작업과 반복 작업은 묶음의 프레임에서 함께 센다. */
    next = 0;
    kw_trig_txn_begin(&x, &trig);
    ADD(0);
    ADD(0);
    ADD(7);
    ADD(3);
    CHECK(kw_trig_txn_commit(&x, 30, NULL) == KW_OK && POST(0, 30) == KW_ENOSPC && POST(0, 31) == KW_OK && POST(0, 31) == KW_OK);
    CHECK(POST(0, 31) == KW_ENOSPC);
    ADD(1);
    refused(&x, 40, KW_ENOSPC);
    for (i = 0; i < next; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    kw_trig_txn_begin(&x, &trig);
    ADD(0);
    ADD(0);
    ADD(1);
    ADD(1);
    ADD(1);
    refused(&x, 50, KW_ENOSPC);
    kw_trig_txn_begin(&x, &trig);                                       /* max_jobs, with frames that have room
         * 프레임에 공간이 있을 때의 max_jobs */
    for (i = 0; i < 10u; i++)
        CHECK(POST(0, 100u + i) == KW_OK);
    ADD(0);
    ADD(0);
    ADD(0);
    refused(&x, 200, KW_ENOSPC);
    CHECK(kw_trig_cancel(&job[next - 4u], NULL) == KW_TRIG_REMOVED && kw_trig_txn_commit(&x, 200, NULL) == KW_OK);
    CHECK(trig.n_jobs == 12u);
    for (i = 0; i < next; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    finish();

    if (!more)
        return;
    /* Each stage has its own limit, and a full one does not matter to a bundle without such jobs.
     * 단계마다 한도가 따로 있다. 한 단계가 가득 차도 그 단계의 작업이 없는 묶음에는 영향이 없다. */
    begin(&uneven[mode == KW_TRIG_SOFT]);
    next = 0;
    kw_trig_txn_begin(&x, &trig);
    for (i = 0; i < 4u; i++)
        ADD(i / 2u);
    CHECK(kw_trig_txn_add(&x, make_in(mode == KW_TRIG_SOFT ? KW_TRIG_ISR : KW_TRIG_SOFT, 100, '.', 0, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_commit(&x, 5, NULL) == KW_OK && trig.n_jobs == 5u);
    CHECK(kw_trig_txn_add(&x, make_in(mode == KW_TRIG_SOFT ? KW_TRIG_ISR : KW_TRIG_SOFT, 101, '.', 0, 0, 0)) == KW_OK);
    refused(&x, 5, KW_ENOSPC);
    CHECK(kw_trig_txn_commit(&x, 6, NULL) == KW_OK);
    for (i = 0; i < 102u; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    finish();
#undef NEW
#undef POST
#undef ADD
}

static void test_limits(void)
{
    memset(job, 0, sizeof(job));
    limits_of(KW_TRIG_ISR, KW_CFG_TRIG_SOFT);
#if KW_CFG_TRIG_SOFT
    limits_of(KW_TRIG_SOFT, 1);
#endif
}

/* ---- a job is missing ---------------------------------------------------
 * 작업 하나가 빠진 경우 */
static void test_failed_add(void)
{
    static const kw_trig_cfg_t no_queue = { .max_hard = 8, .max_jobs = 255 };
    static kw_work_t work;
    static kw_trig_t second;
    kw_trig_ent_t e = { .arg = &work, .mode = KW_TRIG_WORK };
    kw_trig_txn_t x;
    uint32_t i;

    begin(&no_queue);
    CHECK(kw_trig_init(&second, &no_queue) == KW_OK);
    bundle(&x, 0, 2, 'a');
    CHECK(kw_trig_txn_add(&x, &job[0]) == KW_EBUSY);                    /* twice in it: the last one, and not the last one
         * 마지막 작업과 마지막이 아닌 작업을 각각 두 번 넣는다 */
    refused(&x, 1, KW_EBUSY);
    bundle(&x, 0, 2, 'a');
    CHECK(kw_trig_txn_add(&x, &job[1]) == KW_EBUSY && x.n_hard == 2u);
    refused(&x, 1, KW_EBUSY);
    bundle(&x, 0, 1, 'a');
    CHECK(kw_trig_attach(&trig, make(1, 'z', 0, 0, 0), NULL) == KW_OK && kw_trig_txn_add(&x, &job[1]) == KW_EBUSY);
    refused(&x, 1, KW_EBUSY);
    CHECK(kw_trig_attach(&second, make(2, 'z', 0, 0, 0), NULL) == KW_OK && kw_trig_txn_add(&x, &job[2]) == KW_EBUSY);
    CHECK(kw_trig_cancel(&job[2], NULL) == KW_TRIG_REMOVED && kw_trig_destroy(&second) == KW_OK);
    CHECK(kw_trig_cancel(&job[1], NULL) == KW_TRIG_REMOVED);
    /* The first result counts, and later jobs do not make it good.
     * 첫 결과가 유효하다. 이후 작업이 성공해도 바뀌지 않는다. */
    bundle(&x, 0, 1, 'a');
    kw_trig_job_init(&job[2], &e, 0, 0);
    CHECK(kw_trig_txn_add(&x, &job[2]) == KW_ENOTSUP);
    e = (kw_trig_ent_t){ .arg = kw_thread_self(), .bits = 1u << 31, .mode = KW_TRIG_NOTIFY };
    kw_trig_job_init(&job[3], &e, 0, 0);
    CHECK(kw_trig_txn_add(&x, &job[3]) == KW_EINVAL && kw_trig_txn_add(&x, make(4, 'b', 0, 0, 0)) == KW_OK);
    refused(&x, 1, KW_ENOTSUP);
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make(5, 'c', 0, (uint16_t)(HORIZON + 1u), 0)) == KW_EINVAL);
    refused(&x, 1, KW_EINVAL);
    if (!KW_CFG_TRIG_SOFT) {
        kw_trig_txn_begin(&x, &trig);
        CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 5, 'c', 0, 0, 0)) == KW_ENOTSUP);
        refused(&x, 1, KW_ENOTSUP);
    }
    kw_trig_txn_begin(&x, &trig);                                       /* the numbers of a bundle have 8 bits
         * 묶음의 수치는 8비트다 */
    for (i = 0; i < 255u; i++)
        CHECK(kw_trig_txn_add(&x, make(i, '.', i % 2u != 0u ? FIRST : 0u, 1, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make(255, '.', 0, 0, 0)) == KW_ENOSPC && x.n_hard == 255u && x.n_rep_hard == 255u);
    CHECK(kw_trig_txn_commit(&x, 1, NULL) == KW_ENOSPC && trig.n_jobs == 0u);
    CHECK(frame_is("") && kw_trig_frame(&trig) == 1u);
    finish();
}

/* ---- running jobs ------------------------------------------------------
 * 실행 중인 작업 */
static int from_fn[4];
static uint32_t fn_got, fn_mode;

/* Puts itself and job[1] into a bundle for the frame after the next one.
 * 자기 자신과 job[1]을 다다음 프레임의 묶음에 넣는다. */
static void again(const kw_trig_ctx_t *c, void *arg)
{
    kw_trig_txn_t x;

    letter(c, arg);
    kw_trig_txn_begin(&x, c->trig);
    from_fn[0] = kw_trig_txn_add(&x, &job[1]);
    from_fn[1] = kw_trig_txn_add(&x, c->job);
    if (fn_mode == 1u)
        from_fn[2] = kw_trig_cancel(c->job, NULL);
    if (fn_mode == 2u)
        from_fn[2] = kw_trig_post_in(c->trig, c->job, 1, NULL);
    fn_got = 0;
    from_fn[3] = kw_trig_txn_commit(&x, c->frame + 2u, &fn_got);
}

static void test_running(void)
{
    kw_trig_ent_t e = { .fn = again, .arg = (void *)'a', .mode = KW_TRIG_ISR };
    kw_trig_txn_t x;

    begin(&cfg);
    kw_trig_job_init(&job[0], &e, 0, 0);
    (void)make(1, 'b', 0, 0, 0);
    fn_mode = 0;
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && frame_is("a") && from_fn[1] == KW_OK && from_fn[3] == KW_OK);
    CHECK(fn_got == 3u && job[0].due == 3u && trig.n_jobs == 2u && trig.head == &job[1] && trig.tail == &job[0]);
    CHECK(frame_is("") && frame_is("ba") && frame_is("") && frame_is("ba"));    /* job[1] is idle again when job[0] adds it
         * job[0]이 추가할 때 job[1]은 다시 유휴 상태다 */
    fn_mode = 1;                                                        /* cancelled in between: not even job[1] is posted
         * 도중에 취소하면 job[1]조차 등록되지 않는다 */
    CHECK(frame_is("") && frame_is("ba") && from_fn[1] == KW_OK && from_fn[2] == KW_TRIG_RUNNING && from_fn[3] == KW_EBUSY);
    CHECK(fn_got == 0u && kw_trig_cancel(&job[1], NULL) == KW_TRIG_IDLE);
    nothing_left();
    fn_mode = 2;                                                        /* posted in between: that stays
         * 도중에 따로 등록한 작업은 그대로 남는다 */
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && frame_is("a"));
    CHECK(from_fn[1] == KW_OK && from_fn[2] == KW_OK && from_fn[3] == KW_EBUSY && trig.n_jobs == 1u);
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED);
    /* A repeated job goes back into the line by itself, but not after its last run.
     * 반복 작업은 스스로 대기열에 다시 들어가지만 마지막 실행 뒤에는 돌아오지 않는다. */
    fn_mode = 0;
    kw_trig_job_init(&job[0], &e, 5, 2);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && frame_is("a") && from_fn[1] == KW_EBUSY && from_fn[3] == KW_EBUSY);
    CHECK(trig.n_jobs == 1u && job[0].due == kw_trig_frame(&trig) + 5u);
    CHECK(quiet_until(job[0].due - 1u) && frame_is("a") && from_fn[1] == KW_OK && from_fn[3] == KW_OK && trig.n_rep_hard == 1u);
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&job[1], NULL) == KW_TRIG_REMOVED);
    /* Posted by somebody else after the add, which is an error: it is found, and the line stays whole.
     * 추가한 뒤 다른 쪽에서 등록하는 것은 오류다. 이를 감지하고 대기열은 온전하게 유지한다. */
    bundle(&x, 2, 3, 'c');
    CHECK(kw_trig_attach(&trig, &job[3], NULL) == KW_OK);
    CHECK(kw_trig_txn_commit(&x, kw_trig_frame(&trig) + 1u, NULL) == KW_EBUSY && trig.n_jobs == 1u);
    CHECK(frame_is("d"));
    finish();
}

/* ---- the standing list ---------------------------------------------------
 * 상시 목록 */
#define LIST(name, letter_, groups_) \
    static const kw_trig_ent_t name##_ent[] = { { letter, (void *)(letter_), 0, KW_TRIG_ISR, 0, 0 } }; \
    static const kw_trig_set_t name = { name##_ent, 1, 0, (groups_) }
LIST(set_a, 'A', 1u << 1);
LIST(set_b, 'B', 1u << 2);
LIST(set_c, 'C', 0);

static void commit_list(const kw_trig_set_t *set, uint32_t frame)
{
    kw_trig_txn_t x;
    uint32_t got = 0;

    kw_trig_txn_begin(&x, &trig);
    kw_trig_txn_set(&x, set);
    CHECK(kw_trig_txn_commit(&x, frame, &got) == KW_OK && got == frame);
}

static void test_list(void)
{
    kw_trig_txn_t x;

    begin(&cfg);
    commit_list(&set_a, 1);
    CHECK(frame_is("A"));
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make(0, 'x', KW_TRIG_F_GROUP(1), 1, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make(1, 'y', KW_TRIG_F_GROUP(2) | FIRST, 1, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make(2, 'z', 0, 0, 0)) == KW_OK);
    kw_trig_txn_set(&x, &set_a);
    kw_trig_txn_set(&x, &set_b);                                        /* the last one counts / 마지막 것이 적용된다 */
    refused(&x, 1, KW_ELATE);
    CHECK(kw_trig_txn_commit(&x, 4, NULL) == KW_OK);
    CHECK(frame_is("A") && frame_is("A") && frame_is("yBz") && frame_is("yB"));
    /* A bundle that is refused leaves the list alone, and the replacement that waits as well.
     * 묶음이 거부돼도 목록과 대기 중인 교체 요청은 그대로 남는다. */
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED && kw_trig_cancel(&job[1], NULL) == KW_TRIG_REMOVED);
    commit_list(&set_a, 8);
    bundle(&x, 0, 9, 'a');
    kw_trig_txn_set(&x, &set_c);
    refused(&x, 7, KW_ENOSPC);
    refused(&x, 5, KW_ELATE);
    refused(&x, 5u + HORIZON + 1u, KW_EINVAL);
    CHECK(frame_is("B") && frame_is("B") && frame_is("A"));
    /* No list, and a job of a group, which is off then.
     * 목록이 없으면 그룹은 꺼진 상태다. 이 그룹의 작업을 넣는다. */
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make(0, 'x', KW_TRIG_F_GROUP(1), 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make(1, 'y', 0, 0, 0)) == KW_OK);
    kw_trig_txn_set(&x, NULL);
    CHECK(kw_trig_txn_commit(&x, 9, NULL) == KW_OK && frame_is("y"));
    finish();
}

static void test_list_far(void)
{
    static const uint32_t start[] = { 0, 0xFFFFFFF0u, 0xFFFFFFFFu, 0x7FFFFFF0u };
    kw_trig_txn_t x;
    uint32_t i, n;

    for (i = 0; i < 4u; i++) {
        begin(&cfg);
        trig.seq = trig.done = start[i];
        CHECK(kw_trig_set_swap(&trig, &set_a, NULL) == 0);
        bundle(&x, 0, 3, 'a');
        kw_trig_txn_set(&x, &set_b);
        refused(&x, start[i] + HORIZON + 1u, KW_EINVAL);
        CHECK(kw_trig_txn_commit(&x, start[i] + HORIZON, NULL) == KW_OK);
        for (n = 1; n < HORIZON && kw_test_failures == 0; n++)
            CHECK(frame_is("A"));
        CHECK(frame_is("Babc") && frame_is("B") && kw_trig_frame(&trig) == start[i] + HORIZON + 1u);
        finish();
    }
}

static void test_list_replaced(void)
{
    uint32_t from = 0;

    begin(&cfg);
    commit_list(&set_a, 1);
    commit_list(&set_b, 5);
    commit_list(&set_c, 3);                                             /* earlier: set_b never comes
         * 앞당기면 set_b는 오지 않는다 */
    CHECK(frame_is("A") && frame_is("A") && frame_is("C") && frame_is("C") && frame_is("C") && frame_is("C"));
    commit_list(&set_a, 8);
    commit_list(&set_b, 10);                                            /* later: set_a never comes
         * 늦추면 set_a는 오지 않는다 */
    CHECK(frame_is("C") && frame_is("C") && frame_is("C") && frame_is("B"));
    commit_list(&set_a, 13);
    CHECK(kw_trig_set_swap(&trig, &set_c, &from) == 0 && from == 11u);  /* from outside: set_a never comes
         * 외부에서 교체하면 set_a는 오지 않는다 */
    CHECK(frame_is("C") && frame_is("C") && frame_is("C") && frame_is("C"));
    finish();
}

/* Lists in memory that is written over with a function which must never run.
 * 목록이 있는 메모리를 절대 실행하면 안 되는 함수로 덮어쓴다. */
static struct list {
    kw_trig_set_t set;
    kw_trig_ent_t ent;
} lists[4];

static void dead(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    printf("  frame %u uses a list that was free\n", (unsigned)c->frame);
    CHECK(0);
}

static const kw_trig_set_t *live(uint32_t i, char name)
{
    lists[i].ent = (kw_trig_ent_t){ .fn = letter, .arg = (void *)(uintptr_t)name, .mode = KW_TRIG_ISR };
    lists[i].set = (kw_trig_set_t){ .ent = &lists[i].ent, .n_hard = 1 };
    return &lists[i].set;
}
static void release(uint32_t i) { lists[i].ent.fn = dead; }

/* Runs in frame `at`: replaces the list by lists[2] from the frame `ahead` later on.
 * 프레임 `at`에서 실행돼 `ahead`프레임 뒤부터 목록을 lists[2]로 교체한다. */
static uint32_t at, ahead;
static int swap_result;
static void replacer(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    if (c->frame == at && ahead == 0u)
        swap_result = kw_trig_set_swap(c->trig, &lists[2].set, NULL);
    else if (c->frame == at)
        commit_list(&lists[2].set, c->frame + ahead);
}

static void test_list_release(void)
{
    kw_trig_ent_t e = { .fn = replacer, .mode = KW_TRIG_ISR };

    begin(&cfg);
    /* For the next frame, while none runs: *got - 1 is done, so the old one is free at once.
     * 실행 중인 프레임이 없을 때 다음 프레임을 지정한다. *got - 1이 끝났으므로 이전 목록을 즉시 해제할 수 있다. */
    commit_list(live(0, 'a'), 1);
    commit_list(live(1, 'b'), 1);
    release(0);
    CHECK(frame_is("b"));
    commit_list(live(0, 'a'), 2);
    release(1);
    commit_list(live(2, 'c'), 4);                                       /* what is in force already is not taken back
         * 이미 적용된 것은 취소하지 않는다 */
    CHECK(frame_is("a") && frame_is("a"));
    release(0);                                                         /* frame 3 is done / 프레임 3이 끝났다 */
    commit_list(live(3, 'd'), 6);
    CHECK(frame_is("c") && frame_is("c"));
    release(2);
    CHECK(frame_is("d"));
    commit_list(live(0, 'a'), 9);
    commit_list(live(1, 'b'), 8);                                       /* a list whose turn never comes is free at once
         * 차례가 오지 않을 목록은 즉시 해제할 수 있다 */
    release(0);
    CHECK(frame_is("d"));
    release(3);
    CHECK(frame_is("b") && frame_is("b"));

    /* From a function of the frame.
     * 프레임 안의 함수에서 호출한다. */
    kw_trig_job_init(&job[0], &e, 1, 0);
    CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
    commit_list(live(0, 'a'), 12);
    (void)live(2, 'c');
    at = 10;
    ahead = 1;
    CHECK(frame_is("b"));
    release(1);
    release(0);
    CHECK(frame_is("c") && frame_is("c"));
    commit_list(live(0, 'a'), 15);
    at = 13;
    ahead = 0;
    CHECK(frame_is("c") && swap_result == 1);
    release(0);
    CHECK(frame_is("c") && frame_is("c"));
    CHECK(kw_trig_cancel(&job[0], NULL) == KW_TRIG_REMOVED);
    finish();
}

/* List 'b' is the one for the next frame, and no frame runs: 'c' for the frame after that comes behind it.
 * 목록 'b'는 다음 프레임용이고 실행 중인 프레임은 없다. 그다음 프레임용 'c'는 'b' 뒤에 온다. */
static void list_in_force(int how)
{
    kw_trig_ent_t e = { .fn = replacer, .mode = KW_TRIG_ISR };
    uint32_t from = 0, n;

    begin(&cfg);
    commit_list(live(0, 'a'), 1);
    (void)live(2, 'b');
    if (how == 0) {                                                     /* replaced while no frame runs
         * 실행 중인 프레임이 없을 때 교체했다 */
        CHECK(frame_is("a"));
        CHECK(kw_trig_set_swap(&trig, &lists[2].set, &from) == 0 && from == 2u);
    } else if (how == 1) {                                              /* replaced in frame 1, which has ended since
         * 프레임 1에서 교체했고 그 프레임은 이미 끝났다 */
        kw_trig_job_init(&job[0], &e, 0, 0);
        CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK);
        at = 1;
        ahead = 0;
        CHECK(frame_is("a") && swap_result == 1 && kw_trig_done(&trig) == 1u);
    } else {                                                            /* for a frame far ahead, which is the next one now
         * 멀리 있던 프레임이 이제 바로 다음 프레임이다 */
        CHECK(frame_is("a"));
        commit_list(&lists[2].set, 5);
        CHECK(frame_is("a") && frame_is("a") && frame_is("a"));
    }
    n = kw_trig_frame(&trig);
    release(0);
    commit_list(live(1, 'c'), n + 3u);
    CHECK(frame_is("b") && frame_is("b") && kw_trig_done(&trig) == n + 2u);
    release(2);
    CHECK(frame_is("c") && frame_is("c"));
    finish();
}

static void test_list_in_force(void)
{
    int how;

    for (how = 0; how < 3; how++)
        list_in_force(how);
}

/* Replaces the list for the next frame, and then tries to keep the old one until a later frame.
 * 다음 프레임의 목록을 교체한 뒤 이전 목록을 더 나중 프레임까지 유지하려 한다. */
static kw_trig_txn_t *far_txn;
static uint32_t swap_from;
static int far_result, near_result;
static void promiser(const kw_trig_ctx_t *c, void *arg)
{
    kw_trig_txn_t near;

    (void)arg;
    if (at == 0u)
        swap_result = kw_trig_set_swap(c->trig, &lists[1].set, &swap_from);
    else
        commit_list(&lists[1].set, c->frame + 1u);
    far_result = kw_trig_txn_commit(far_txn, c->frame + 5u, NULL);
    kw_trig_txn_begin(&near, c->trig);                                  /* for the same frame it is the last one that counts
         * 같은 프레임에는 마지막 것이 적용된다 */
    kw_trig_txn_set(&near, &lists[2].set);
    near_result = kw_trig_txn_commit(&near, c->frame + 1u, NULL);
}

static void test_list_promised(void)
{
    kw_trig_ent_t e = { .fn = promiser, .mode = KW_TRIG_ISR };
    kw_trig_txn_t x;
    uint32_t n;

    begin(&cfg);
    for (at = 0; at < 2u; at++) {                                       /* 0: kw_trig_set_swap(), 1: a bundle
         * 0이면 kw_trig_set_swap(), 1이면 묶음이다 */
        n = kw_trig_frame(&trig) + 1u;
        commit_list(live(0, 'a'), n);
        (void)live(1, 'b');
        (void)live(2, 'c');
        kw_trig_txn_begin(&x, &trig);
        CHECK(kw_trig_txn_add(&x, make(1, 'x', 0, 0, 0)) == KW_OK);
        kw_trig_txn_set(&x, live(3, 'd'));
        far_txn = &x;
        kw_trig_job_init(&job[0], &e, 0, 0);
        CHECK(kw_trig_attach(&trig, &job[0], NULL) == KW_OK && frame_is("a"));
        CHECK(far_result == KW_EBUSY && near_result == KW_OK && trig.n_jobs == 0u);
        if (at == 0u)
            CHECK(swap_result == 1 && swap_from == n + 1u);
        CHECK(kw_trig_wait(&trig, n, KW_NO_WAIT) == KW_OK);
        release(0);
        release(1);
        CHECK(kw_trig_txn_commit(&x, n + 3u, NULL) == KW_OK);           /* no frame runs: the same bundle is taken now
             * 실행 중인 프레임이 없어 이제 같은 묶음이 허용된다 */
        CHECK(frame_is("c") && frame_is("c") && frame_is("dx"));
        CHECK(kw_trig_set_swap(&trig, NULL, NULL) == 0);
    }
    finish();
}

/* ---- the soft stage ----------------------------------------------------
 * 소프트 단계 */
#if KW_CFG_TRIG_SOFT
static kw_trig_txn_t *now_txn;
static int now_result;
static uint32_t now_got, now_frame;

static void now_fn(const kw_trig_ctx_t *c, void *arg)
{
    letter(c, arg);
    now_got = 0;
    now_result = kw_trig_txn_commit(now_txn, now_frame, &now_got);
}

/* A frame in which an ISR function commits x for that frame.
 * ISR 함수가 해당 프레임에 x를 커밋하는 프레임. */
static int now_is(kw_trig_txn_t *x, const char *expected)
{
    kw_trig_ent_t e = { .fn = now_fn, .arg = (void *)'!', .mode = KW_TRIG_ISR };

    kw_trig_job_init(&job[200], &e, 0, 0);
    CHECK(kw_trig_attach(&trig, &job[200], &now_frame) == KW_OK);
    now_txn = x;
    return frame_is(expected);
}

static void test_soft(void)
{
    static const kw_trig_ent_t ent[] = {
        { letter, (void *)'1', 0, KW_TRIG_ISR, 0, 0 }, { letter, (void *)'2', 0, KW_TRIG_SOFT, 0, 0 },
    };
    static const kw_trig_set_t set = { ent, 1, 1, 1u << 3 };
    kw_trig_txn_t x;
    uint32_t i;

    begin(&cfg);
    kw_trig_txn_begin(&x, &trig);                                       /* both stages and a list / 두 단계와 목록 하나 */
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 0, 'a', 0, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_ISR, 1, 'b', 0, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 2, 'c', FIRST, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_ISR, 3, 'd', FIRST, 1, 2)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 4, 'e', 0, 1, 2)) == KW_OK);
    kw_trig_txn_set(&x, &set);
    CHECK(kw_trig_txn_commit(&x, 2, NULL) == KW_OK && trig.n_rep_hard == 1u && trig.n_rep_soft == 1u);
    CHECK(frame_is("") && frame_is("d1bc2ae") && frame_is("d12e") && frame_is("12"));

    /* For the frame whose ISR stage runs, among SOFT jobs that it has already.
     * ISR 단계가 실행 중인 프레임에서 기존 SOFT 작업 사이에 넣는다. */
    CHECK(kw_trig_attach(&trig, make_in(KW_TRIG_SOFT, 5, 'p', 0, 0, 0), NULL) == KW_OK);
    CHECK(kw_trig_attach(&trig, make_in(KW_TRIG_SOFT, 6, 'q', FIRST, 0, 0), NULL) == KW_OK);
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 0, 'a', 0, 2, 2)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 1, 'b', FIRST, 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 2, 'c', KW_TRIG_F_GROUP(4), 0, 0)) == KW_OK);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 3, 'd', KW_TRIG_F_GROUP(3), 0, 0)) == KW_OK);
    CHECK(now_is(&x, "1!qb2pad") && now_result == KW_OK && now_got == 5u);
    CHECK(frame_is("12") && frame_is("12a"));
    nothing_left();
    /* Not with work of the ISR stage, or with a list; and not when that stage has ended.
     * ISR 단계 작업이나 목록이 있으면 안 되고 해당 단계가 끝난 뒤에도 안 된다. */
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, 0, 'a', 0, 0, 0)) == KW_OK);
    refused(&x, 7, KW_ELATE);
    kw_trig_txn_set(&x, &set);
    CHECK(now_is(&x, "1!2") && now_result == KW_ELATE && now_got == 0u);
    kw_trig_txn_begin(&x, &trig);
    CHECK(kw_trig_txn_add(&x, &job[0]) == KW_OK && kw_trig_txn_add(&x, make(1, 'b', 0, 0, 0)) == KW_OK);
    CHECK(now_is(&x, "1!2") && now_result == KW_ELATE);
    kw_trig_txn_begin(&x, &trig);
    CHECK(now_is(&x, "1!2") && now_result == KW_ELATE);                 /* nothing in it / 내용이 없다 */
    nothing_left();
    /* Its limits: the jobs of this frame, and with a repeated one those of the frames to come.
     * 한도는 이번 프레임의 작업에 적용하며 반복 작업이면 앞으로 올 프레임의 작업에도 적용한다. */
    for (i = 0; i < 6u; i++)
        CHECK(kw_trig_attach(&trig, make_in(KW_TRIG_SOFT, 10u + i, 'x', 0, 0, 0), NULL) == KW_OK);
    kw_trig_txn_begin(&x, &trig);
    for (i = 0; i < 3u; i++)
        CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, i, 'a', 0, 0, 0)) == KW_OK);
    CHECK(now_is(&x, "1!2xxxxxx") && now_result == KW_ENOSPC);
    for (i = 0; i < 5u; i++)
        CHECK(kw_trig_attach(&trig, make_in(KW_TRIG_SOFT, 10u + i, 'x', 0, 0, 0), NULL) == KW_OK);
    CHECK(now_is(&x, "1!2xxxxxaaa") && now_result == KW_OK);
    for (i = 0; i < 7u; i++)
        CHECK(kw_trig_post_in(&trig, make_in(KW_TRIG_SOFT, 10u + i, 'x', 0, 0, 0), 3, NULL) == KW_OK);
    for (i = 0; i < 3u; i++)
        CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, i, 'a', 0, i == 0u, 1)) == KW_OK);
    CHECK(now_is(&x, "1!2aaa") && now_result == KW_OK);                 /* 7 + 1, and 3 now: never more than 8
         * 7 + 1이고 지금은 3이다. 절대로 8을 넘지 않는다 */
    for (i = 0; i < 2u; i++)
        CHECK(kw_trig_txn_add(&x, make_in(KW_TRIG_SOFT, i, 'a', 0, 1, 1)) == KW_OK);
    CHECK(now_is(&x, "1!2") && now_result == KW_ENOSPC);                /* 7 + 2 / 합계 7 + 2 */
    CHECK(frame_is("12xxxxxxx"));
    finish();
}
#endif

/* ---- cost --------------------------------------------------------------
 * 비용 */
static void test_walk(void)
{
    static const kw_trig_cfg_t wide = { .max_hard = 255, .max_jobs = 255 };
    kw_trig_txn_t x;
    uint32_t i, w;

    begin(&wide);
    for (i = 0; i < 200u; i++)
        CHECK(kw_trig_post(&trig, make(i, '.', 0, 0, 0), 100u + 2u * i, NULL) == KW_OK);
    bundle(&x, 200, 5, 'a');                                /* its own jobs, twice: behind all the others
                                                             * 자체 작업을 두 번씩, 다른 모든 작업 뒤에서 */
    w = kw_trig_walked;
    CHECK(kw_trig_txn_commit(&x, 499, NULL) == KW_OK && kw_trig_walked - w == 10u);
    bundle(&x, 205, 5, 'a');                                /* and once those up to its frame
                                                             * 그리고 해당 프레임까지의 작업을 한 번씩 */
    w = kw_trig_walked;
    CHECK(kw_trig_txn_commit(&x, 101, NULL) == KW_OK && kw_trig_walked - w == 11u);
    bundle(&x, 210, 5, 'a');
    w = kw_trig_walked;
    CHECK(kw_trig_txn_commit(&x, 498, NULL) == KW_OK && kw_trig_walked - w == 10u + 205u);
    bundle(&x, 215, 5, 'a');                                /* a repeated job: all / 반복 작업이면 전부 */
    CHECK(kw_trig_txn_add(&x, make(220, '.', 0, 1, 0)) == KW_OK);
    w = kw_trig_walked;
    CHECK(kw_trig_txn_commit(&x, 1, NULL) == KW_OK && kw_trig_walked - w == 12u + 215u);
    bundle(&x, 221, 35, 'a');                               /* one too many: the line is not walked at all
                                                             * 하나가 초과하면 대기열을 아예 순회하지 않는다 */
    w = kw_trig_walked;
    CHECK(kw_trig_txn_commit(&x, 101, NULL) == KW_ENOSPC && kw_trig_walked - w == 35u);
    for (i = 0; i < 256u; i++)
        (void)kw_trig_cancel(&job[i], NULL);
    finish();
}

/* ---- several cores -----------------------------------------------------
 * 여러 코어 */
#define POSTERS 3u
#define PARTS   4u
#define ROUNDS  1200u
static struct poster {
    kw_trig_job_t job[PARTS];
    uint32_t frame[PARTS], runs[PARTS];             /* of each job / 각 작업의 값 */
    uint32_t in, late;
} posters[POSTERS];
static kw_thread_t th[POSTERS + 1u];
static uint32_t stacks[POSTERS + 1u][1024];
static uint32_t stop;

static void note(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t *frame = (uint32_t *)arg;

    PUT(frame[0], c->frame);
    COUNT(frame[PARTS]);                            /* runs[] stands behind frame[] / runs[]는 frame[] 뒤에 있다 */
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
    uint32_t i, k, r = (uint32_t)(p - posters) * 7919u + 1u, frame, got;
    int a;

    for (i = 0; i < ROUNDS && kw_test_failures == 0; i++) {
        kw_trig_txn_t x;

        r = r * 1103515245u + 12345u;
        frame = kw_trig_frame(&trig) + ((r >> 16) % 16u == 0u ? 0u : 1u + (r >> 20) % 3u);
        kw_trig_txn_begin(&x, &trig);
        for (k = 0; k < PARTS; k++)
            CHECK(kw_trig_txn_add(&x, &p->job[(k + i) % PARTS]) == KW_OK);
        for (k = 0; k < (r >> 24); k++)                         /* so that the frame may begin before the commit
                                                                 * 커밋 전에 프레임이 시작될 수도 있게 한다 */
            __asm__ volatile("");
        got = ~frame;
        a = kw_trig_txn_commit(&x, frame, &got);
        CHECK(a == KW_OK || a == KW_ELATE);
        if (a != KW_OK) {
            CHECK((int32_t)(kw_trig_frame(&trig) - frame) >= 0 && got == ~frame);
            p->late++;                                          /* a run that comes all the same is one too many later on
                                                                 * 그래도 실행되면 나중에 실행 횟수가 한 번 초과된다 */
        } else {
            CHECK(got == frame);
            p->in++;
            AWAIT(past(frame));
        }
        for (k = 0; k < PARTS; k++) {
            CHECK(kw_trig_cancel(&p->job[k], NULL) == KW_TRIG_IDLE && GET(p->runs[k]) == p->in);
            if (a == KW_OK)
                CHECK(GET(p->frame[k]) == frame);
        }
    }
}

static void test_race(void)
{
    static const kw_trig_cfg_t wide = { .max_hard = PARTS * POSTERS, .max_soft = PARTS * POSTERS, .max_jobs = PARTS * POSTERS };
    uint32_t i, k;

    begin(&wide);
    for (i = 0; i < POSTERS; i++)
        for (k = 0; k < PARTS; k++) {
            kw_trig_ent_t e = { .fn = note, .arg = &posters[i].frame[k], .flags = k == 1u ? FIRST : 0u,
                                .mode = KW_CFG_TRIG_SOFT && k == 2u ? KW_TRIG_SOFT : KW_TRIG_ISR };

            kw_trig_job_init(&posters[i].job[k], &e, 0, 0);
        }
    for (i = 0; i <= POSTERS; i++)
        CHECK(kw_thread_create(&th[i], "t", i < POSTERS ? poster_main : source_main, i < POSTERS ? &posters[i] : NULL,
                               stacks[i], sizeof(stacks[i]), 10, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < POSTERS; i++) {
        CHECK(kw_thread_join(&th[i], 10u * AWAIT_TICKS) == KW_OK);
        CHECK(posters[i].in + posters[i].late == ROUNDS && posters[i].in > 0u && posters[i].late > 0u);
    }
    PUT(stop, 1u);
    CHECK(kw_thread_join(&th[POSTERS], AWAIT_TICKS) == KW_OK);
    finish();
}

KW_TESTS_BEGIN
    KW_TEST(test_order)
    KW_TEST(test_nothing)
    KW_TEST(test_limits)
    KW_TEST(test_failed_add)
    KW_TEST(test_running)
    KW_TEST(test_list)
    KW_TEST(test_list_far)
    KW_TEST(test_list_replaced)
    KW_TEST(test_list_release)
    KW_TEST(test_list_in_force)
    KW_TEST(test_list_promised)
#if KW_CFG_TRIG_SOFT
    KW_TEST(test_soft)
#endif
    KW_TEST(test_walk)
    KW_TEST(test_race)
KW_TESTS_END
