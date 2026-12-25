/* The jobs of a trigger (kw/kw_trig.h) against a model: an array in which every job has a frame and a number that says when
 * it came. The model searches the whole array for each question and has no line, no hints and no counters.
 *
 * Both get the same random calls: posts for near, far, past and impossible frames, cancels, other lists, frames; from outside
 * and from the functions of the jobs. Compared are every result, every frame number that a call returns, which function runs
 * when, and after each call the line itself.
 *
 *   test_model           from frame 0, with narrow and wide limits
 *   test_model_wrap      many short runs in which the frame numbers pass zero */
#include "kw_test.h"
#include <kw/kw_trig.h>

#define JOBS 24u
#define NOTHING 0xDEADBEEFu             /* a result that was not written */

extern uint32_t kw_trig_walked;
uint32_t kw_trig_walked;                /* jobs that the trigger has visited with its lock held */

static kw_trig_t trig, other;
static kw_trig_job_t job[JOBS];
static kw_sem_t sem;

enum where { IDLE, LINE, WAITS, RUNS };
static struct model {
    enum where at;
    int again;                          /* RUNS: it has been posted again and is in the line, too */
    int off;                            /* RUNS: cancelled */
    int first, sem, repeated;
    uint32_t group, due, came, period, count;
} m[JOBS];
static uint32_t now, came, sems, groups, next_groups, listed, next_listed, list_runs, frame_open;
static uint32_t max_hard, max_jobs, late_posts, ops, runs, answers[8];

static uint32_t state;
static uint32_t rnd(uint32_t n)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % n;
}

/* ---- the model --------------------------------------------------------- */
static int in_line(const struct model *j) { return j->at == LINE || (j->at == RUNS && j->again); }
/* A running job that will come back holds its place. */
static int comes_back(const struct model *j)
{
    return j->at == RUNS && !j->again && !j->off && j->repeated;
}
static int counted(const struct model *j) { return in_line(j) || j->at == WAITS || comes_back(j); }

static int model_post(uint32_t i, uint32_t frame)
{
    struct model *j = &m[i];
    uint32_t k, n, f, total = 0, rep = 0, most = 0, d = frame - now;

    if (j->at == LINE || j->at == WAITS || (j->at == RUNS && (j->again || j->off)))
        return KW_EBUSY;
    if (d == 0u || d >= 0x80000000u) {
        late_posts++;
        return KW_ELATE;
    }
    if (d > KW_CFG_TRIG_HORIZON)
        return KW_EINVAL;
    for (k = 0; k < JOBS; k++) {
        if (k == i || !counted(&m[k]))
            continue;
        total++;
        rep += m[k].period != 0u;
        if (!in_line(&m[k]) || m[k].period != 0u)
            continue;
        for (n = 0, f = 0; f < JOBS; f++)           /* how many share the frame of k */
            n += f != i && in_line(&m[f]) && m[f].period == 0u && m[f].due == m[k].due;
        if ((j->period != 0u || m[k].due == frame) && n > most)
            most = n;
    }
    if (total + 1u > max_jobs || most + rep + 1u > max_hard)
        return KW_ENOSPC;
    j->due = frame;
    j->came = came++;
    if (j->at == RUNS)
        j->again = 1;
    else
        j->at = LINE;
    return KW_OK;
}

static int model_cancel(uint32_t i, uint32_t *from)
{
    struct model *j = &m[i];

    if (j->at == IDLE)
        return KW_TRIG_IDLE;
    if (j->at == RUNS) {
        j->off = 1;
        j->again = 0;
        *from = now + 1u;
        return KW_TRIG_RUNNING;
    }
    j->at = IDLE;
    *from = j->due;
    return KW_TRIG_REMOVED;
}

/* The function of the running job has returned. */
static void model_end(void)
{
    uint32_t i;

    for (i = 0; i < JOBS; i++) {
        struct model *j = &m[i];

        if (j->at != RUNS)
            continue;
        if (comes_back(j)) {
            j->due += j->period;
            j->came = came++;
            j->at = LINE;
        } else {
            j->at = j->again ? LINE : IDLE;
        }
        j->again = j->off = 0;
    }
}

/* The next job of this frame that calls a function, or JOBS. What comes before it and calls none is done on the way. */
static uint32_t model_next(int first)
{
    uint32_t i, best;

    for (;;) {
        model_end();
        for (best = JOBS, i = 0; i < JOBS; i++)
            if (m[i].at == WAITS && (best == JOBS || m[i].first > m[best].first ||
                                     (m[i].first == m[best].first && m[i].came < m[best].came)))
                best = i;
        if (best == JOBS || (first && !m[best].first))
            return JOBS;
        m[best].at = RUNS;
        m[best].repeated = m[best].period != 0u;
        if ((groups >> m[best].group & 1u) == 0u)
            continue;                               /* moves on without a run */
        if (m[best].period != 0u && m[best].count == 1u)
            m[best].repeated = 0;
        else if (m[best].count != 0u)
            m[best].count--;
        if (!m[best].sem)
            return best;
        sems++;
    }
}

/* ---- both -------------------------------------------------------------- */
/* The line of the trigger holds what the model says, in its order, and all links and counters are right. */
static void compare(void)
{
    const kw_trig_job_t *p, *prev = NULL;
    uint32_t i, n = 0, total = 0, rep = 0, bad = 0;

    for (i = 0; i < JOBS; i++) {
        total += counted(&m[i]);
        rep += counted(&m[i]) && m[i].period != 0u;
        n += in_line(&m[i]);
        bad += (m[i].at == IDLE) != (job[i].trig == NULL) || (m[i].at == IDLE && job[i].state != 0u) || job[i].missed != 0u;
    }
    for (p = trig.head; p != NULL && n != 0u; prev = p, p = p->next, n--) {
        const struct model *a = &m[p - job], *b = prev != NULL ? &m[prev - job] : NULL;

        bad += !in_line(a) || p->prev != prev || p->due != a->due;
        if (b != NULL)
            bad += !((int32_t)(b->due - a->due) < 0 || (b->due == a->due && (b->first > a->first ||
                                                                          (b->first == a->first && b->came < a->came))));
    }
    bad += p != NULL || n != 0u || trig.tail != prev;
    for (i = 0; i < 2u; i++)
        if (trig.hint[i] != NULL)
            bad += !in_line(&m[trig.hint[i] - job]) || trig.hint[i]->due != trig.seq + 1u || m[trig.hint[i] - job].first != (int)i;
    CHECK(bad == 0u);
    CHECK(trig.n_jobs == total && trig.n_rep_hard == rep && trig.n_rep_soft == 0u);
    CHECK(sem.count == sems && kw_trig_frame(&trig) == now);
}

static void fn(const kw_trig_ctx_t *c, void *arg);
static void list_fn(const kw_trig_ctx_t *c, void *arg);
static const kw_trig_ent_t list_ent[] = { { .fn = list_fn, .mode = KW_TRIG_ISR } };
static const kw_trig_set_t lists[] = { { list_ent, 1, 0, 0xFFFFu }, { list_ent, 1, 0, 0x0002u }, { NULL, 0, 0, 0x0004u } };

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
    }
    e.flags = (uint8_t)((m[i].first ? KW_TRIG_F_FIRST : 0u) | KW_TRIG_F_GROUP(m[i].group));
    kw_trig_job_init(&job[i], &e, (uint16_t)m[i].period, (uint16_t)m[i].count);
}

static uint32_t some_distance(void)
{
    switch (rnd(12)) {
    case 0:  return 0u - rnd(4);                            /* this frame or one before it */
    case 1:  return KW_CFG_TRIG_HORIZON - 1u + rnd(4);      /* at the limit */
    case 2:  return 1u + rnd(KW_CFG_TRIG_HORIZON);
    case 3:  return rnd(8) != 0u ? 1u : 0x7FFFFFFEu + rnd(4);
    default: return 1u + rnd(5);
    }
}

static void one_call(void)
{
    uint32_t i = rnd(JOBS), r = rnd(16), d, got = NOTHING, want = NOTHING, before = kw_trig_walked, jobs = trig.n_jobs;
    int a, b;

    ops++;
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
        i = rnd(4);
        a = kw_trig_set_swap(&trig, i < 3u ? &lists[i] : NULL, &got);
        b = (int)frame_open;
        want = now + 1u;
        next_groups = 1u | (i < 3u ? lists[i].groups : 0u);
        next_listed = i < 2u;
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
    CHECK(model_next(1) == JOBS);                           /* all with KW_TRIG_F_FIRST have run, and no other */
    list_runs++;
    compare();
    if (rnd(4) == 0u)
        one_call();
}

static void one_frame(void)
{
    uint32_t i, key;

    now++;
    for (i = 0; i < JOBS; i++)
        if (m[i].at == LINE && m[i].due == now)
            m[i].at = WAITS;
    groups = next_groups;
    listed = next_listed;
    list_runs = 0;
    frame_open = 1;
    key = kw_irq_lock();
    kw_trig_fire(&trig);
    kw_irq_unlock(key);
    CHECK(model_next(0) == JOBS);
    CHECK(list_runs == listed && kw_trig_done(&trig) == now);
    frame_open = 0;
    compare();
}

static void one_run(uint32_t seed, uint32_t start, uint32_t calls)
{
    static const uint8_t limits[][2] = { { 6, 16 }, { 2, 24 }, { 24, 24 }, { 8, 5 }, { 1, 1 }, { 255, 255 }, { 4, 12 }, { 0, 3 } };
    static kw_trig_cfg_t cfg;
    static const kw_trig_cfg_t cfg_other = { .max_hard = 1, .max_jobs = 1 };
    uint32_t i;

    state = seed * 2654435761u | 1u;
    max_hard = limits[seed % 8u][0];
    max_jobs = limits[seed % 8u][1];
    cfg = (kw_trig_cfg_t){ .max_hard = (uint8_t)max_hard, .max_jobs = (uint8_t)max_jobs };
    kw_sem_init(&sem, 0, 0x7FFFFFFF);
    CHECK(kw_trig_init(&trig, &cfg) == KW_OK && kw_trig_init(&other, &cfg_other) == KW_OK);
    trig.seq = trig.done = now = start;
    came = sems = next_listed = late_posts = 0;
    next_groups = 1;
    for (i = 0; i < JOBS; i++)
        prepare(i);
    for (i = ops; ops - i < calls && kw_test_failures == 0;) {
        if (rnd(4) == 0u)
            one_frame();
        else
            one_call();
    }
    CHECK((trig.stats.late_post & 0xFFFFu) == (KW_CFG_TRIG_STATS ? late_posts & 0xFFFFu : 0u));
    if (trig.n_jobs != 0u)
        CHECK(kw_trig_destroy(&trig) == KW_EBUSY);
    for (i = 0; i < JOBS; i++)
        CHECK(kw_trig_cancel(&job[i], NULL) == (m[i].at != IDLE ? KW_TRIG_REMOVED : KW_TRIG_IDLE));
    CHECK(trig.n_jobs == 0u && trig.n_rep_hard == 0u && trig.head == NULL && trig.tail == NULL);
    CHECK(kw_trig_destroy(&trig) == KW_OK && kw_trig_destroy(&other) == KW_OK);
    if (kw_test_failures != 0)
        printf("  seed %u, start %u, call %u, frame %u\n", (unsigned)seed, (unsigned)start, (unsigned)ops, (unsigned)now);
}

/* Every kind of answer has come, so nothing of the comparison was idle. */
static void seen(uint32_t calls)
{
    uint32_t i;

    CHECK(ops >= calls && runs > calls / 20u);
    for (i = 0; i < 8u; i++)
        CHECK(answers[i] > 50u);
    memset(answers, 0, sizeof(answers));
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
        CHECK(now < 0x10000u);                              /* it has passed zero */
    }
    seen(1000000);
}

KW_TESTS_BEGIN
    KW_TEST(test_model)
    KW_TEST(test_model_wrap)
KW_TESTS_END
