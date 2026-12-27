/* The jobs of a trigger (kw/kw_trig.h) against a model: an array in which every job has a frame and a number that says when
 * it came. The model searches the whole array for each question and has no line, no hints and no counters.
 *
 * Both get the same random calls: posts for near, far, past and impossible frames, bundles of jobs and lists, cancels, other
 * lists, frames; from outside and from the functions of the jobs. A bundle is to the model a post for each of its jobs, all of
 * which are taken back if one fails. Compared are every result, every frame number that a call returns, which function runs
 * when, every report, and after each call the lists themselves.
 *
 * With KW_CFG_TRIG_SOFT=1 there are SOFT jobs and entries, too. Their functions, and the reports about them, start further
 * frames, as a more urgent interrupt does. The line of the soft stage is off: the test runs the stage where the CPU would.
 *
 *   test_model           from frame 0, with narrow and wide limits
 *   test_model_wrap      many short runs in which the frame numbers pass zero
 * 트리거(kw/kw_trig.h)의 작업을 모델과 대조한다. 모델은 각 작업의 프레임과 도착 순번을 담은 배열이다. 조회마다 배열 전체를
 * 검색하며 대기열, 힌트, 카운터가 없다. 둘에 같은 무작위 호출을 적용한다. 가까운 프레임, 먼 프레임, 이미 지난 프레임, 불가능한
 * 프레임에 등록하고 작업과 목록의 묶음, 취소, 다른 목록, 프레임을 시험한다. 외부와 작업 함수 안에서 모두 호출한다. 모델은
 * 묶음의 각 작업을 따로 등록하고 하나라도 실패하면 모두 회수한다. 모든 결과와 호출이 반환하는 프레임 번호, 함수별 실행 시점,
 * 모든 보고를 비교하고 호출마다 목록 자체도 비교한다. KW_CFG_TRIG_SOFT=1이면 SOFT 작업과 항목도 있다. 관련 함수와 보고는 더
 * 높은 우선순위의 인터럽트처럼 추가 프레임을 시작한다. 소프트 단계 라인은 끄고 CPU가 실행할 지점에서 테스트가 직접 단계를
 * 실행한다. test_model은 프레임 0부터 엄격한 한도와 넉넉한 한도로 실행한다. test_model_wrap은 프레임 번호가 0을 지나는 짧은
 * 실행을 여러 번 반복한다. */
#include "kw_test.h"
#include <kw/kw_trig.h>
#include <kw/kw_arch.h>
#if KW_CFG_TRIG_SOFT
#include "devicetree_facts.h"
#endif

#define JOBS 24u
#define NOTHING 0xDEADBEEFu             /* a result that was not written / 기록하지 않은 결과값 */

extern uint32_t kw_trig_walked;
uint32_t kw_trig_walked;                /* jobs that the trigger has visited with its lock held
                                         * 트리거가 잠금을 잡은 채 방문한 작업들 */

static kw_trig_t trig, other;
static kw_trig_job_t job[JOBS];
static kw_sem_t sem;

enum where { IDLE, LINE, WAITS, RUNS };
static struct model {
    enum where at;
    enum where again;                   /* RUNS: it has been posted again and is in the line, or waits, too. Else IDLE
                                         * RUNS이면 다시 등록돼 대기열에 있거나 대기 중이기도 하다. 그 외에는 IDLE이다 */
    int off;                            /* RUNS: cancelled / RUNS일 때 취소됐다 */
    int first, sem, repeated;
    int soft, run_late, mute;           /* mute: its group is off in the frame for which it waits
                                         * mute이면 기다리는 프레임에서 소속 그룹이 꺼져 있다 */
    uint32_t group, due, came, period, count, missed;
    uint32_t frame;                     /* RUNS: of this run / RUNS일 때 이번 실행의 값 */
} m[JOBS];
/* Lists with SOFT entries: the one whose turn has not come, the one in work. n: entries, 0: none.
 * SOFT 항목이 있는 목록 중 아직 차례가 오지 않은 목록과 작업 중인 목록이다. n은 항목 수이고 0이면 없다. */
static struct soft_list {
    uint32_t frame, n, next;
} waiting_list, work_list;
static uint32_t now, came, sems, groups, next_groups, listed, next_listed, list_runs, frame_open;
static uint32_t max_hard, max_soft, max_jobs, late_posts, ops, runs, answers[13];
static uint32_t next_from;              /* the frame of the last replacement of the list / 마지막으로 목록을 교체한 프레임 */
static uint32_t promised;               /* lists that were refused because of one for the next frame
                                         * 다음 프레임에 적용될 목록 때문에 거부된 목록들 */
static uint32_t isr_open, n_soft_on, next_n_soft, last_done, dropped, overruns, want_overrun, lost_frame, want_lost, reports[4];
static uint32_t will_run;               /* job of which a report has said that it runs late, or JOBS
                                         * 실행이 늦다고 보고된 작업 또는 JOBS */

static uint32_t state;
static uint32_t rnd(uint32_t n)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % n;
}

/* ---- the model ---------------------------------------------------------
 * 모델 */
static int in_line(const struct model *j) { return j->at == LINE || (j->at == RUNS && j->again == LINE); }
static int waits(const struct model *j) { return j->at == WAITS || (j->at == RUNS && j->again == WAITS); }
/* A running job that will come back holds its place.
 * 실행 중이며 다시 돌아올 작업은 자리를 유지한다. */
static int comes_back(const struct model *j)
{
    return j->at == RUNS && j->again == IDLE && !j->off && j->repeated;
}
static int counted(const struct model *j) { return in_line(j) || waits(j) || comes_back(j); }
/* j stands before k in the line, or in the list of the soft stage.
 * 대기열이나 소프트 단계 목록에서 j가 k보다 앞에 있다. */
static int before(const struct model *j, const struct model *k)
{
    return (int32_t)(j->due - k->due) < 0 || (j->due == k->due && (j->first > k->first ||
                                                                   (j->first == k->first && j->came < k->came)));
}

static int model_post(uint32_t i, uint32_t frame)
{
    struct model *j = &m[i];
    uint32_t k, n, f, total = 0, rep = 0, most = 0, d = frame - now;

    int same, for_now = d == 0u && j->soft && isr_open;

    if (j->at == LINE || j->at == WAITS || (j->at == RUNS && (j->again != IDLE || j->off)))
        return KW_EBUSY;
    if ((d == 0u && !for_now) || d >= 0x80000000u) {
        late_posts++;
        return KW_ELATE;
    }
    if (d > KW_CFG_TRIG_HORIZON)
        return KW_EINVAL;
    for (k = 0; k < JOBS; k++) {
        if (k == i || !counted(&m[k]))
            continue;
        total++;
        same = m[k].soft == j->soft;                /* the other stage has a limit of its own / 다른 단계에는 별도 한도가 있다 */
        rep += same && m[k].period != 0u;
        if (!same || m[k].period != 0u || !(in_line(&m[k]) || (for_now && waits(&m[k]) && m[k].due == now)))
            continue;
        for (n = 0, f = 0; f < JOBS; f++)           /* how many share the frame of k / k와 프레임을 공유하는 작업 수 */
            n += f != i && (in_line(&m[f]) || waits(&m[f])) && m[f].soft == j->soft && m[f].period == 0u && m[f].due == m[k].due;
        if ((j->period != 0u || m[k].due == frame) && n > most)
            most = n;
    }
    if (total + 1u > max_jobs || most + rep + 1u > (j->soft ? max_soft : max_hard))
        return KW_ENOSPC;
    j->due = frame;
    j->came = came++;
    j->mute = for_now && (groups >> j->group & 1u) == 0u;
    if (j->at == RUNS)
        j->again = for_now ? WAITS : LINE;
    else
        j->at = for_now ? WAITS : LINE;
    return KW_OK;
}

/* The list of the last replacement is in force.
 * 마지막으로 교체한 목록이 적용된다. */
static void model_list_on(void)
{
    groups = next_groups;
    listed = next_listed;
    n_soft_on = next_n_soft;
}

/* lists[i], or none, from `frame` on.
 * `frame`부터 lists[i]를 쓰거나 목록을 두지 않는다. */
static void model_list(uint32_t i, uint32_t frame);

/* What kw_trig_txn_add() says about a job that is not in the bundle yet.
 * 아직 묶음에 없는 작업에 대한 kw_trig_txn_add()의 반환값. */
static int model_add(const struct model *j)
{
    return j->at == IDLE || (j->at == RUNS && j->again == IDLE && !j->off && !j->repeated) ? KW_OK : KW_EBUSY;
}

/* list: number of a list, or -1 for none.
 * list는 목록 번호이며 없으면 -1이다. */
static int model_commit(const uint32_t *id, uint32_t n, int list, uint32_t frame)
{
    static struct model was[JOBS];
    uint32_t i, came_was = came, d = frame - now, hard = 0;
    int r = KW_OK;

    for (i = 0; i < n; i++)
        hard += !m[id[i]].soft;
    if (d >= 0x80000000u || (d == 0u && !(isr_open && n != 0u && hard == 0u && list < 0))) {
        late_posts++;
        return KW_ELATE;
    }
    if (d > KW_CFG_TRIG_HORIZON)
        return KW_EINVAL;
    if (list >= 0 && d != 1u && frame_open && next_from == now + 1u) {      /* the list in use has been promised to end now
         * 현재 사용 중인 목록은 지금 사용이 끝나기로 되어 있다 */
        promised++;
        return KW_EBUSY;
    }
    memcpy(was, m, sizeof(m));
    for (i = 0; i < n && r == KW_OK; i++)
        r = model_post(id[i], frame);
    if (r != KW_OK) {
        memcpy(m, was, sizeof(m));
        came = came_was;
    } else if (list >= 0) {
        model_list((uint32_t)list, frame);
    }
    return r;
}

static int model_cancel(uint32_t i, uint32_t *from)
{
    struct model *j = &m[i];

    if (j->at == IDLE)
        return KW_TRIG_IDLE;
    if (j->at == RUNS) {
        j->off = 1;
        j->again = IDLE;
        *from = j->frame + 1u;
        return KW_TRIG_RUNNING;
    }
    j->at = IDLE;
    *from = j->due;
    return KW_TRIG_REMOVED;
}

/* A repeated job goes on. Frames that have started already are lost to it, and count as runs, but not while its group is off. 0:
 * it had no run left.
 * 반복 작업을 이어 간다. 이미 시작된 프레임은 놓친 것으로 보고 실행 횟수에 포함하되 그룹이 꺼진 동안은 제외한다. 0이면 남은
 * 실행이 없었다. */
static int model_move_on(struct model *j)
{
    for (j->due += j->period; (int32_t)(now - j->due) >= 0; j->due += j->period) {
        if ((groups >> j->group & 1u) == 0u)
            continue;
        j->missed++;
        if (j->count == 1u)
            return 0;
        j->count -= j->count != 0u;
    }
    return 1;
}

/* The function of the running job of this stage has returned.
 * 이 단계에서 실행 중인 작업의 함수가 복귀했다. */
static void model_end(int soft)
{
    uint32_t i;

    for (i = 0; i < JOBS; i++) {
        struct model *j = &m[i];

        if (j->at != RUNS || j->soft != soft)
            continue;
        if (comes_back(j) && model_move_on(j)) {
            j->came = came++;
            j->at = LINE;
        } else {
            j->at = j->again;
        }
        j->again = IDLE;
        j->off = 0;
    }
}

/* The job of this stage whose turn is next, or JOBS.
 * 이 단계에서 다음 차례인 작업 또는 JOBS. */
static uint32_t model_first(int soft)
{
    uint32_t i, best = JOBS;

    for (i = 0; i < JOBS; i++)
        if (m[i].at == WAITS && m[i].soft == soft && (best == JOBS || before(&m[i], &m[best])))
            best = i;
    return best;
}

static void model_begin(struct model *j)
{
    j->at = RUNS;
    j->frame = j->due;
    j->repeated = j->period != 0u;
    if (j->mute)
        return;                                     /* moves on without a run / 실행 없이 다음으로 넘어간다 */
    if (j->period != 0u && j->count == 1u)
        j->repeated = 0;
    else if (j->count != 0u)
        j->count--;
}

/* The next job of this frame that calls a function, or JOBS. What comes before it and calls none is done on the way.
 * 이 프레임에서 다음으로 함수를 호출할 작업 또는 JOBS다. 앞에 있는 함수 호출 없는 작업은 지나가며 처리한다. */
static uint32_t model_next(int first)
{
    uint32_t best;

    for (;;) {
        model_end(0);
        best = model_first(0);
        if (best == JOBS || (first && !m[best].first))
            return JOBS;
        model_begin(&m[best]);
        if (m[best].mute)
            continue;
        if (!m[best].sem)
            return best;
        sems++;
    }
}

/* What the soft stage does next, as far as the application sees it. `i`: the job, or the entry of the list.
 * 애플리케이션에서 보이는 소프트 단계의 다음 동작이다. `i`는 작업 또는 목록 항목이다. */
struct event {
    enum { NONE, JOB_RUNS, JOB_LATE, JOB_DROPPED, ENTRY_RUNS, ENTRY_DROPPED, LIST_DROPPED } what;
    uint32_t i, frame, late;
};

static struct event model_soft(void)
{
    struct soft_list *w = &work_list;
    struct event e = { NONE, 0, 0, 0 };
    struct model *j;

    for (;;) {
        model_end(1);
        e.frame = w->frame;
        e.late = now - w->frame;
        if (w->next < w->n) {
            e.i = w->next++;
            e.what = e.late == 0u ? ENTRY_RUNS : ENTRY_DROPPED;
            if (e.late != 0u && e.i == 0u) {
                e.what = LIST_DROPPED;
                w->next = w->n;
            }
            dropped += e.what == LIST_DROPPED ? w->n : e.what == ENTRY_DROPPED;
            return e;
        }
        w->n = w->next = 0;
        e.i = model_first(1);
        j = &m[e.i % JOBS];
        if (waiting_list.n != 0u && (e.i == JOBS || (int32_t)(waiting_list.frame - j->due) < 0 ||
                                     (waiting_list.frame == j->due && !j->first))) {
            *w = waiting_list;
            waiting_list.n = 0;
            continue;
        }
        if (e.i == JOBS)
            return e;                               /* NONE / 해당 없음(NONE) */
        model_begin(j);
        if (j->mute)
            continue;
        e.frame = j->frame;
        e.late = now - e.frame;
        e.what = e.late == 0u ? JOB_RUNS : e.late == 1u && j->run_late ? JOB_LATE : JOB_DROPPED;
        j->missed += e.what == JOB_DROPPED;
        dropped += e.what == JOB_DROPPED;
        return e;
    }
}

/* ---- both --------------------------------------------------------------
 * 두 구현 */
/* The line of the trigger holds what the model says, in its order, and all links and counters are right.
 * 트리거 대기열이 모델과 같은 내용과 순서이며 모든 링크와 카운터가 올바르다. */
static void compare(void)
{
    const kw_trig_job_t *p, *prev = NULL;
    uint32_t i, n = 0, total = 0, rep = 0, bad = 0, rep_soft = 0, soft = 0, done = kw_trig_done(&trig);

    for (i = 0; i < JOBS; i++) {
        total += counted(&m[i]);
        rep += counted(&m[i]) && m[i].period != 0u && !m[i].soft;
        rep_soft += counted(&m[i]) && m[i].period != 0u && m[i].soft;
        soft += waits(&m[i]) && m[i].soft;
        n += in_line(&m[i]);
        bad += (m[i].at == IDLE) != (job[i].trig == NULL) || (m[i].at == IDLE && job[i].state != 0u) ||
               job[i].missed != (uint16_t)m[i].missed;
        /* Of a frame that is done nothing is left.
         * 끝난 프레임의 흔적이 남지 않는다. */
        bad += (waits(&m[i]) && (int32_t)(done - m[i].due) >= 0) || (m[i].at == RUNS && (int32_t)(done - m[i].frame) >= 0);
    }
    for (p = trig.head; p != NULL && n != 0u; prev = p, p = p->next, n--) {
        const struct model *a = &m[p - job], *b = prev != NULL ? &m[prev - job] : NULL;

        bad += !in_line(a) || p->prev != prev || p->due != a->due;
        if (b != NULL)
            bad += !before(b, a);
    }
    bad += p != NULL || n != 0u || trig.tail != prev;
    for (i = 0; i < 2u; i++)
        if (trig.hint[i] != NULL)
            bad += !in_line(&m[trig.hint[i] - job]) || trig.hint[i]->due != trig.seq + 1u || m[trig.hint[i] - job].first != (int)i;
    CHECK(bad == 0u);
    CHECK(trig.n_jobs == total && trig.n_rep_hard == rep && trig.n_rep_soft == rep_soft);
    if (!KW_CFG_TRIG_SOFT)
        CHECK(trig.n_jobs == total && trig.n_rep_hard == rep && trig.n_rep_soft == 0u);
    for (prev = NULL, p = trig.soft[0]; p != NULL && soft != 0u; prev = p, p = p->next, soft--)
        bad += !waits(&m[p - job]) || !m[p - job].soft || p->prev != prev || p->due != m[p - job].due ||
               (prev != NULL && !before(&m[prev - job], &m[p - job]));
    bad += p != NULL || soft != 0u || trig.soft[1] != prev;
    bad += (trig.soft_set[1].set != NULL) != (waiting_list.n != 0u);
    bad += waiting_list.n != 0u && (trig.soft_set[1].frame != waiting_list.frame || (int32_t)(done - waiting_list.frame) >= 0);
    bad += work_list.n != 0u && (int32_t)(done - work_list.frame) >= 0;
    bad += (int32_t)(done - last_done) < 0 || (done == now) != (frame_open == 0u);
    last_done = done;
    CHECK(bad == 0u);
    CHECK(sem.count == sems && kw_trig_frame(&trig) == now);
}

static void fn(const kw_trig_ctx_t *c, void *arg);
static void list_fn(const kw_trig_ctx_t *c, void *arg);
static void soft_fn(const kw_trig_ctx_t *c, void *arg);
static void list_soft_fn(const kw_trig_ctx_t *c, void *arg);
static const kw_trig_ent_t list_ent[] = {
    { .fn = list_fn, .mode = KW_TRIG_ISR }, { .fn = list_soft_fn, .arg = (void *)0, .mode = KW_TRIG_SOFT },
    { .fn = list_soft_fn, .arg = (void *)1, .mode = KW_TRIG_SOFT }, { .fn = list_soft_fn, .arg = (void *)2, .mode = KW_TRIG_SOFT },
};
static const kw_trig_set_t lists[] = {
    { list_ent, 1, 0, 0xFFFFu }, { list_ent, 1, 0, 0x0002u }, { NULL, 0, 0, 0x0004u },
#if KW_CFG_TRIG_SOFT
    { list_ent, 1, 3, 0xFFFFu }, { list_ent + 1, 0, 2, 0x0002u }, { list_ent, 1, 1, 0x0004u },
#endif
};
#define LISTS (sizeof(lists) / sizeof(lists[0]))

static void model_list(uint32_t i, uint32_t frame)
{
    if (!frame_open && next_from == now + 1u)       /* no frame runs: the one before is in force already
                                                     * 실행 중인 프레임이 없어 앞선 목록이 이미 적용 중이다 */
        model_list_on();
    next_groups = 1u | (i < LISTS ? lists[i].groups : 0u);
    next_listed = i < LISTS && lists[i].n_hard != 0u;
    next_n_soft = i < LISTS ? lists[i].n_soft : 0u;
    next_from = frame;
}

static void prepare(uint32_t i)
{
    kw_trig_ent_t e = { .fn = fn, .arg = &job[i], .mode = KW_TRIG_ISR };
    uint32_t r = rnd(8);

    memset(&m[i], 0, sizeof(m[i]));
    m[i].first = rnd(4) == 0u;
    m[i].group = rnd(3) != 0u ? 0u : 1u + rnd(2);
    m[i].sem = rnd(4) == 0u;
    m[i].period = r < 4u ? 0u : r < 6u ? 1u : r < 7u ? 1u + rnd(5) : 1u + rnd(KW_CFG_TRIG_HORIZON);
    m[i].count = rnd(3) == 0u ? 0u : 1u + rnd(6);
    if (m[i].sem) {
        e.mode = KW_TRIG_SEM;
        e.arg = &sem;
    } else if (KW_CFG_TRIG_SOFT && rnd(2) != 0u) {
        m[i].soft = 1;
        m[i].run_late = rnd(2) != 0u;
        e.mode = KW_TRIG_SOFT;
        e.fn = soft_fn;
    }
    e.flags = (uint8_t)((m[i].first ? KW_TRIG_F_FIRST : 0u) | (m[i].run_late ? KW_TRIG_F_RUN_LATE : 0u) |
                        KW_TRIG_F_GROUP(m[i].group));
    kw_trig_job_init(&job[i], &e, (uint16_t)m[i].period, (uint16_t)m[i].count);
}

static uint32_t some_distance(void)
{
    switch (rnd(12)) {
    case 0:  return 0u - rnd(4);                            /* this frame or one before it / 이 프레임 또는 이전 프레임 */
    case 4:  return 0;
    case 1:  return KW_CFG_TRIG_HORIZON - 1u + rnd(4);      /* at the limit / 한도에 도달했다 */
    case 2:  return 1u + rnd(KW_CFG_TRIG_HORIZON);
    case 3:  return rnd(8) != 0u ? 1u : 0x7FFFFFFEu + rnd(4);
    default: return 1u + rnd(5);
    }
}

/* A bundle of some jobs and perhaps a list.
 * 작업 몇 개와 선택적으로 목록 하나를 담은 묶음. */
static void one_bundle(void)
{
    kw_trig_txn_t x;
    uint32_t id[8], n = 0, k, i, tries = rnd(8), d = some_distance(), got = NOTHING, before_ = kw_trig_walked, jobs = trig.n_jobs;
    int a, b, err = KW_OK, list = rnd(4) == 0u ? (int)rnd(LISTS + 1u) : -1, for_now = isr_open && KW_CFG_TRIG_SOFT && rnd(2) != 0u;

    if (for_now) {                                          /* what the frame that runs can still take
                                                             * 실행 중인 프레임이 더 받을 수 있는 것 */
        d = 0;
        list = rnd(8) == 0u ? list : -1;
    }
    kw_trig_txn_begin(&x, &trig);
    while (tries-- != 0u) {
        i = rnd(JOBS);
        if (m[i].at == IDLE && rnd(2) != 0u) {
            for (k = 0; k < n && id[k] != i; k++)
                ;
            if (k == n)
                prepare(i);
        }
        if ((for_now && !m[i].soft && rnd(16) != 0u) || (model_add(&m[i]) != KW_OK && rnd(8) != 0u))
            continue;                                       /* else hardly any bundle would be whole
                                                             * 그렇지 않으면 온전한 묶음이 거의 없어진다 */
        for (k = 0; k < n && id[k] != i; k++)
            ;
        if (k < n && rnd(8) != 0u)
            continue;
        b = k < n ? KW_EBUSY : model_add(&m[i]);
        a = kw_trig_txn_add(&x, &job[i]);
        CHECK(a == b);
        if (b == KW_OK)
            id[n++] = i;
        else
            err = b;
    }
    if (list >= 0)
        kw_trig_txn_set(&x, (uint32_t)list < LISTS ? &lists[list] : NULL);
    CHECK(kw_trig_walked == before_);
    a = kw_trig_txn_commit(&x, now + d, &got);
    b = err != KW_OK ? err : model_commit(id, n, list, now + d);
    CHECK(a == b && got == (b == KW_OK ? now + d : NOTHING));
    CHECK(kw_trig_walked - before_ <= jobs + 2u * n);
    if (n > 1u || b != KW_OK)
        answers[b == KW_OK && d == 0u ? 12 : b == KW_OK ? 8 : b == KW_ELATE ? 9 : b == KW_ENOSPC ? 10 : b == KW_EBUSY ? 11 : 4]++;
    compare();
}

static void one_call(void)
{
    uint32_t i = rnd(JOBS), r = rnd(19), d, got = NOTHING, want = NOTHING, before = kw_trig_walked, jobs = trig.n_jobs;
    int a, b;

    ops++;
    if (r >= 16u) {
        one_bundle();
        return;
    }
    if (r < 9u) {
        if (m[i].at == IDLE && rnd(2) != 0u)
            prepare(i);
        d = some_distance();
        if (r < 5u) {
            a = kw_trig_post(&trig, &job[i], now + d, &got);
            b = model_post(i, now + d);
        } else if (d == 1u && r < 7u) {
            a = kw_trig_attach(&trig, &job[i], &got);
            b = model_post(i, now + 1u);
        } else {
            a = kw_trig_post_in(&trig, &job[i], d, &got);
            b = d == 0u || d > KW_CFG_TRIG_HORIZON ? KW_EINVAL : model_post(i, now + d);
        }
        if (b == KW_OK)
            want = now + d;
        CHECK(kw_trig_walked - before <= jobs);
        answers[b == KW_OK ? 0 : b == KW_ELATE ? 1 : b == KW_ENOSPC ? 2 : b == KW_EBUSY ? 3 : 4]++;
    } else if (r < 13u) {
        a = kw_trig_cancel(&job[i], &got);
        b = model_cancel(i, &want);
        CHECK(kw_trig_walked == before);
        answers[5 + b]++;
    } else if (r < 14u) {
        i = rnd(LISTS + 1u);
        a = kw_trig_set_swap(&trig, i < LISTS ? &lists[i] : NULL, &got);
        b = (int)frame_open;
        want = now + 1u;
        model_list(i, want);
    } else {
        a = kw_trig_post_in(&other, &job[i], 1, m[i].at != IDLE ? &got : NULL);
        b = m[i].at != IDLE ? KW_EBUSY : KW_OK;
        if (a == KW_OK)
            CHECK(other.head == &job[i] && kw_trig_cancel(&job[i], NULL) == KW_TRIG_REMOVED);
        CHECK(other.n_jobs == 0u && other.head == NULL);
    }
    CHECK(a == b);
    CHECK(got == want);
    compare();
}

static void fn(const kw_trig_ctx_t *c, void *arg)
{
    uint32_t i = model_next(list_runs == 0u && listed != 0u), n;

    CHECK(i < JOBS && arg == &job[i % JOBS] && c->job == arg);
    CHECK(c->trig == &trig && c->frame == now && c->late == 0u && c->ent == &c->job->e && c->job->due == now);
    runs++;
    compare();
    for (n = rnd(3); n != 0u && kw_test_failures == 0; n--)
        one_call();
}

static void list_fn(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    CHECK(c->job == NULL && c->frame == now && list_runs == 0u);
    CHECK(model_next(1) == JOBS);                           /* all with KW_TRIG_F_FIRST have run, and no other
                                                             * KW_TRIG_F_FIRST가 있는 작업만 모두 실행됐다 */
    list_runs++;
    compare();
    if (rnd(4) == 0u)
        one_call();
}

/* A frame up to the end of its ISR stage.
 * 한 프레임의 ISR 단계가 끝날 때까지 실행한다. */
static void start_frame(int in_soft_stage)
{
    uint32_t i, key;

    now++;
    if ((int32_t)(now - next_from) >= 0)
        model_list_on();
    for (i = 0; i < JOBS; i++) {
        if (!in_line(&m[i]) || m[i].due != now)
            continue;
        *(m[i].at == RUNS ? &m[i].again : &m[i].at) = WAITS;
        m[i].mute = (groups >> m[i].group & 1u) == 0u;
    }
    want_overrun = in_soft_stage != 0;
    overruns += want_overrun;
    want_lost = 0;
    if (n_soft_on != 0u) {
        want_lost = waiting_list.n;                 /* only one list can wait for its turn
                                                     * 차례를 기다릴 수 있는 목록은 하나뿐이다 */
        lost_frame = waiting_list.frame;
        dropped += want_lost;
        waiting_list = (struct soft_list){ .frame = now, .n = n_soft_on };
    }
    list_runs = 0;
    frame_open = isr_open = 1;
    key = kw_irq_lock();
    kw_trig_fire(&trig);
    kw_irq_unlock(key);
    isr_open = 0;
    CHECK(model_next(0) == JOBS);
    CHECK(want_overrun == 0u && want_lost == 0u);
}

/* What any function or report of the soft stage may do.
 * 소프트 단계의 함수나 보고가 할 수 있는 동작. */
static void in_soft(void)
{
    uint32_t n;

    compare();
    for (n = rnd(3); n != 0u && kw_test_failures == 0; n--) {
        if (rnd(4) == 0u) {
            start_frame(1);
            compare();
        } else {
            one_call();
        }
    }
}

static void soft_fn(const kw_trig_ctx_t *c, void *arg)
{
    struct event e = { JOB_RUNS, will_run, c->frame, 1 };

    if (will_run == JOBS)
        e = model_soft();
    will_run = JOBS;
    CHECK(e.what == JOB_RUNS && e.i < JOBS && arg == &job[e.i % JOBS] && c->job == arg && c->ent == &c->job->e);
    CHECK(c->trig == &trig && c->frame == e.frame && c->late == e.late && m[e.i % JOBS].frame == e.frame);
    runs++;
    in_soft();
}

static void list_soft_fn(const kw_trig_ctx_t *c, void *arg)
{
    struct event e = model_soft();

    CHECK(e.what == ENTRY_RUNS && arg == (void *)(uintptr_t)e.i && c->job == NULL && c->ent->arg == arg);
    CHECK(c->trig == &trig && c->frame == e.frame && c->late == 0u);
    in_soft();
}

static void on_miss(const kw_trig_ctx_t *c, int reason)
{
    struct event e;

    CHECK(c->trig == &trig);
    if (isr_open != 0u && reason == KW_TRIG_MISS_OVERRUN) {
        CHECK(want_overrun == 1u && c->frame == now - 1u && c->late == 1u && c->ent == NULL && c->job == NULL);
        want_overrun = 0;
        reports[0]++;
        return;
    }
    if (isr_open != 0u) {
        CHECK(reason == KW_TRIG_MISS_SET && want_lost != 0u && c->frame == lost_frame && c->late == now - lost_frame);
        CHECK(c->ent == NULL && c->job == NULL);
        want_lost = 0;
        reports[1]++;
        return;
    }
    e = model_soft();
    CHECK(c->frame == e.frame && c->late == e.late);
    switch (e.what) {
    case JOB_LATE:
        CHECK(reason == KW_TRIG_MISS_LATE && c->job == &job[e.i] && c->ent == &c->job->e);
        will_run = e.i;
        reports[2]++;
        break;
    case JOB_DROPPED:
        CHECK(reason == KW_TRIG_MISS_DROP && c->job == &job[e.i] && c->ent == &c->job->e);
        break;
    case ENTRY_DROPPED:
        CHECK(reason == KW_TRIG_MISS_DROP && c->job == NULL && c->ent->arg == (void *)(uintptr_t)e.i);
        break;
    default:
        CHECK(e.what == LIST_DROPPED && reason == KW_TRIG_MISS_SET && c->job == NULL && c->ent == NULL);
        reports[3]++;
        break;
    }
    in_soft();
}

static void one_frame(void)
{
    start_frame(0);
#if KW_CFG_TRIG_SOFT
    {
        uint32_t key = kw_irq_lock();

        kw_trig_soft_run();
        kw_irq_unlock(key);
    }
#endif
    CHECK(model_soft().what == NONE);
    CHECK(list_runs == listed && kw_trig_done(&trig) == now);
    frame_open = 0;
    compare();
}

static void one_run(uint32_t seed, uint32_t start, uint32_t calls)
{
    static const uint8_t limits[][2] = { { 6, 16 }, { 2, 24 }, { 24, 24 }, { 8, 5 }, { 1, 1 }, { 255, 255 }, { 4, 12 }, { 0, 3 } };
    static const uint8_t soft_limits[] = { 6, 3, 24, 1, 2, 255, 0 };
    static kw_trig_cfg_t cfg;
    static const kw_trig_cfg_t cfg_other = { .max_hard = 1, .max_soft = 1, .max_jobs = 1 };
    uint32_t i;

    state = seed * 2654435761u | 1u;
    max_hard = limits[seed % 8u][0];
    max_jobs = limits[seed % 8u][1];
    max_soft = soft_limits[seed % 7u];
    cfg = (kw_trig_cfg_t){ .on_miss = on_miss, .max_hard = (uint8_t)max_hard, .max_soft = (uint8_t)max_soft,
                           .max_jobs = (uint8_t)max_jobs };
    kw_sem_init(&sem, 0, 0x7FFFFFFF);
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_init(&other, &cfg_other) == KW_OK);
#if KW_CFG_TRIG_SOFT
    kw_arch_irq_disable(KW_DT_TRIG_SOFT_IRQ);
#endif
    trig.seq = trig.done = now = last_done = start;
    came = sems = next_listed = late_posts = next_n_soft = dropped = overruns = 0;
    waiting_list.n = work_list.n = work_list.next = 0;
    will_run = JOBS;
    next_groups = 1;
    next_from = start;
    model_list_on();
    for (i = 0; i < JOBS; i++)
        prepare(i);
    for (i = ops; ops - i < calls && kw_test_failures == 0;) {
        if (rnd(4) == 0u)
            one_frame();
        else
            one_call();
    }
    CHECK((trig.stats.late_post & 0xFFFFu) == (KW_CFG_TRIG_STATS ? late_posts & 0xFFFFu : 0u));
    CHECK(trig.stats.dropped == (KW_CFG_TRIG_STATS ? dropped & 0xFFFFu : 0u));
    CHECK(trig.stats.overrun == (KW_CFG_TRIG_STATS ? overruns & 0xFFFFu : 0u) && trig.stats.refire == 0u);
    if (trig.n_jobs != 0u)
        CHECK(kw_trig_destroy(&trig) == KW_EBUSY);
    for (i = 0; i < JOBS; i++)
        CHECK(kw_trig_cancel(&job[i], NULL) == (m[i].at != IDLE ? KW_TRIG_REMOVED : KW_TRIG_IDLE));
    CHECK(trig.n_jobs == 0u && trig.n_rep_hard == 0u && trig.head == NULL && trig.tail == NULL);
    CHECK(kw_trig_destroy(&trig) == KW_OK && kw_trig_destroy(&other) == KW_OK);
    if (kw_test_failures != 0)
        printf("  seed %u, start %u, call %u, frame %u\n", (unsigned)seed, (unsigned)start, (unsigned)ops, (unsigned)now);
}

/* Every kind of answer has come, so nothing of the comparison was idle.
 * 모든 종류의 응답이 나와 비교 항목을 빠짐없이 검사했다. */
static void seen(uint32_t calls)
{
    uint32_t i;

    CHECK(ops >= calls && runs > calls / 20u);
    for (i = 0; i < (KW_CFG_TRIG_SOFT ? 13u : 12u); i++)
        CHECK(answers[i] > 50u);
    for (i = 0; i < 4u && KW_CFG_TRIG_SOFT; i++)
        CHECK(reports[i] > 50u);
    CHECK(promised > 50u);
    promised = 0;
    memset(answers, 0, sizeof(answers));
    memset(reports, 0, sizeof(reports));
    ops = runs = 0;
}

static void test_model(void)
{
    uint32_t seed;

    for (seed = 1; seed <= 400u && kw_test_failures == 0; seed++)
        one_run(seed, 0, 2500);
    seen(1000000);
}

static void test_model_wrap(void)
{
    uint32_t seed;

    for (seed = 1; seed <= 5000u && kw_test_failures == 0; seed++) {
        one_run(seed + 10000u, 0xFFFFFFF0u, 200);
        CHECK(now < 0x10000u);                              /* it has passed zero / 0을 지났다 */
    }
    seen(1000000);
}

KW_TESTS_BEGIN
    KW_TEST(test_model)
    KW_TEST(test_model_wrap)
KW_TESTS_END
