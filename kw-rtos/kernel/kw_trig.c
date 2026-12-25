/* kw-rtos triggers (kw/kw_trig.h).
 *
 * Each trigger has one lock, which decides what belongs to a frame; no function of a list or of a job is called with it
 * held. The list of all triggers has a lock of its own, and the two are never held together.
 *
 * The posted jobs of a trigger stand in one line, sorted by frame, then KW_TRIG_F_FIRST before the others, then by the order
 * in which they came. Every job in it is due after the frame that runs. A walk along the line has the lock, so it visits a
 * job at most once, and max_jobs bounds it. */
#include <string.h>
#include "kw_internal.h"
#include <kw/kw_trig.h>
#include <kw/kw_export.h>

/* Modules are compiled against these, and no option may change them. The host has pointers of another size. */
#define SIZE_IS(type, bytes) _Static_assert(sizeof(void *) != 4u || sizeof(type) == (bytes), "size of " #type)
SIZE_IS(kw_trig_ent_t, 16u);
SIZE_IS(kw_trig_ctx_t, 24u);
SIZE_IS(kw_trig_set_t, 8u);
SIZE_IS(kw_trig_job_t, 40u);
SIZE_IS(kw_trig_txn_t, 32u);
SIZE_IS(kw_trig_cfg_t, 24u);
SIZE_IS(kw_trig_stats_t, 24u);
SIZE_IS(kw_trig_t, 148u);

/* kw_trig_t.stage */
#define STAGE_ISR 0x01u

/* kw_trig_job_t.state. A job that is idle has none of these, and its field trig is NULL. */
#define JOB_LINE 0x01u          /* in the line */
#define JOB_RUN  0x02u          /* taken out of it for the frame that runs; its turn has not come */
#define JOB_BUSY 0x04u          /* its turn: what it does is being done, without the lock */
#define JOB_SEAT 0x08u          /* with BUSY: goes back into the line by itself, and is still counted for that */
#define JOB_OFF  0x10u          /* with BUSY: cancelled */

#if KW_CFG_TRIG_STATS
#define STAT(x) ((void)(x))
#else
#define STAT(x) ((void)0)
#endif

/* A test counts the jobs that are visited with the lock held. */
#ifdef KW_TRIG_COUNT_WALK
extern uint32_t kw_trig_walked;
#define WALK() ((void)kw_trig_walked++)
#else
#define WALK() ((void)0)
#endif

#if KW_CFG_TRIG_SOFT
#define IS_SOFT(j) ((j)->e.mode == KW_TRIG_SOFT)
#else
#define IS_SOFT(j) 0            /* never posted */
#endif
#define IS_FIRST(j) (((j)->e.flags & KW_TRIG_F_FIRST) != 0u)

static kw_spinlock_t reg_lock;
static kw_trig_t *reg_first;

/* The link that points to t, or the empty one at the end. reg_lock held. */
static kw_trig_t **reg_find(const kw_trig_t *t)
{
    kw_trig_t **p = &reg_first;

    while (*p != NULL && *p != t)
        p = &(*p)->reg_next;
    return p;
}

int kw_trig_init(kw_trig_t *t, const kw_trig_cfg_t *cfg)
{
    int r = KW_EINVAL;
    uint32_t key;

    if (t == NULL || cfg == NULL || cfg->max_jobs == 0u)
        return KW_EINVAL;
    key = kw_spin_lock(&reg_lock);
    if (*reg_find(t) == NULL) {
        memset(t, 0, sizeof(*t));
        t->cfg = cfg;
        kw_evt_init(&t->evt);
        t->reg_next = reg_first;
        reg_first = t;
        r = KW_OK;
    }
    kw_spin_unlock(&reg_lock, key);
    return r;
}

int kw_trig_destroy(kw_trig_t *t)
{
    kw_trig_t **p;
    uint32_t key = kw_spin_lock(&reg_lock);
    int found = t != NULL && *reg_find(t) != NULL, busy;

    kw_spin_unlock(&reg_lock, key);
    if (!found)
        return KW_EINVAL;                   /* before anything looks into *t */
    key = kw_spin_lock(&t->lock);
    busy = t->n_jobs != 0u || t->done != t->seq;
    kw_spin_unlock(&t->lock, key);
    if (busy)
        return KW_EBUSY;
    key = kw_spin_lock(&reg_lock);
    p = reg_find(t);
    if (*p != NULL)
        *p = t->reg_next;
    kw_spin_unlock(&reg_lock, key);
    return KW_OK;
}

kw_trig_t *kw_trig_find(const char *name)
{
    kw_trig_t *t;
    uint32_t key;

    if (name == NULL)
        return NULL;
    /* The names are compared with the lock held: one may lie in a module that is being unloaded. */
    key = kw_spin_lock(&reg_lock);
    for (t = reg_first; t != NULL; t = t->reg_next)
        if (t->cfg->name != NULL && strcmp(t->cfg->name, name) == 0)
            break;
    kw_spin_unlock(&reg_lock, key);
    return t;
}

uint32_t kw_trig_frame(const kw_trig_t *t)
{
    return kw_arch_load(&t->seq);
}

uint32_t kw_trig_done(const kw_trig_t *t)
{
    uint32_t n = kw_arch_load(&t->done);

    kw_smp_mb();                            /* the caller may now reuse what the stages read */
    return n;
}

static void miss(const kw_trig_t *t, const kw_trig_ctx_t *c, int reason)
{
    if (t->cfg->on_miss != NULL)
        t->cfg->on_miss(c, reason);
}

/* One entry of the ISR stage, c->ent. No lock held. */
static void run_hard(const kw_trig_t *t, const kw_trig_ctx_t *c)
{
    const kw_trig_ent_t *e = c->ent;

    switch (e->mode) {
    case KW_TRIG_WORK:
#if KW_CFG_WORKQ
        if (t->cfg->wq != NULL && kw_work_submit(t->cfg->wq, (kw_work_t *)e->arg) != 0)
            break;
#endif
        miss(t, c, KW_TRIG_MISS_WORK);
        break;
    case KW_TRIG_NOTIFY:
        if (kw_thread_notify((kw_thread_t *)e->arg, e->bits) != KW_OK)
            miss(t, c, KW_TRIG_MISS_WAKE);
        break;
    case KW_TRIG_SEM:
        if (kw_sem_give((kw_sem_t *)e->arg) != KW_OK)
            miss(t, c, KW_TRIG_MISS_WAKE);
        break;
    default:
        e->fn(c, e->arg);
        break;
    }
}

/* ---- jobs -------------------------------------------------------------- */
/* The trigger of a job tells which lock guards the job, so it is read without one: a single word. */
static kw_trig_t *owner(const kw_trig_job_t *j)
{
    return *(kw_trig_t *const volatile *)&j->trig;
}

/* The last access to a job: its memory is the caller's from then on. */
static void idle(kw_trig_job_t *j)
{
    j->state = 0;
    kw_smp_mb();
    *(kw_trig_t *volatile *)&j->trig = NULL;
}

/* Count a job (n = 1) or take it out of the count (n = -1). A repeated one counts in every frame, whatever its period: so a
 * frame never gets more jobs than it may have when one goes back into the line, which cannot fail. */
static void book(kw_trig_t *t, const kw_trig_job_t *j, int n)
{
    uint8_t *rep = IS_SOFT(j) ? &t->n_rep_soft : &t->n_rep_hard;

    t->n_jobs = (uint8_t)(t->n_jobs + n);
    if (j->period != 0u)
        *rep = (uint8_t)(*rep + n);
}

/* p, which is in the line, stands before j. */
static int in_front(const kw_trig_job_t *p, const kw_trig_job_t *j)
{
    int32_t d = (int32_t)(p->due - j->due);

    return d < 0 || (d == 0 && (IS_FIRST(p) || !IS_FIRST(j)));
}

/* The place of j in the line: behind the job that is returned, or at the front for NULL.
 *   most   NULL for a job that is counted already. Else gets how many jobs that run once, for the stage of j, one frame has:
 *          the frame of j, or for a repeated j the fullest frame of all, which takes a walk along the whole line */
static kw_trig_job_t *place(const kw_trig_t *t, const kw_trig_job_t *j, uint32_t *most)
{
    int whole = most != NULL && j->period != 0u;
    uint32_t frame = j->due, n = 0, max;
    kw_trig_job_t *p = NULL, *q;

    if (!whole) {
        p = t->tail;
        if (p != NULL && !in_front(p, j)) {
            p = NULL;
            if (frame == t->seq + 1u) {
                p = t->hint[IS_FIRST(j)];
                if (p == NULL)
                    p = t->hint[1];                 /* the others of the frame stand behind the first ones */
            }
        }
        if (most != NULL)
            for (q = p; q != NULL && q->due == frame; q = q->prev) {
                WALK();
                n += q->period == 0u && IS_SOFT(q) == IS_SOFT(j);
            }
    }
    max = n;
    for (q = p != NULL ? p->next : t->head; q != NULL; q = q->next) {
        if (in_front(q, j))
            p = q;
        else if (!whole && (most == NULL || q->due != frame))
            break;
        WALK();
        if (whole && q->due != frame) {
            frame = q->due;
            n = 0;
        }
        if (q->due == frame && q->period == 0u && IS_SOFT(q) == IS_SOFT(j) && ++n > max)
            max = n;
    }
    if (most != NULL)
        *most = max;
    return p;
}

static void put_behind(kw_trig_t *t, kw_trig_job_t *j, kw_trig_job_t *p)
{
    kw_trig_job_t *q = p != NULL ? p->next : t->head;

    j->prev = p;
    j->next = q;
    *(p != NULL ? &p->next : &t->head) = j;
    *(q != NULL ? &q->prev : &t->tail) = j;
    if (j->due == t->seq + 1u)
        t->hint[IS_FIRST(j)] = j;
}

/* Take j out of the list with these ends. */
static void take(kw_trig_job_t **first, kw_trig_job_t **last, kw_trig_job_t *j)
{
    *(j->prev != NULL ? &j->prev->next : first) = j->next;
    *(j->next != NULL ? &j->next->prev : last) = j->prev;
}

/* Everything that can be said about a job without the lock. */
static int check(const kw_trig_t *t, const kw_trig_job_t *j)
{
    uint32_t period = j->period;            /* a comparison of 16 bits with a horizon of 65535 is an error for the compiler */

    if (j->e.mode > KW_TRIG_SEM || period > KW_CFG_TRIG_HORIZON)
        return KW_EINVAL;
    if (j->e.mode == KW_TRIG_NOTIFY && (j->e.bits >> 31) != 0u)
        return KW_EINVAL;
    if (j->e.mode == KW_TRIG_SOFT && !KW_CFG_TRIG_SOFT)
        return KW_ENOTSUP;
    if (j->e.mode == KW_TRIG_WORK && (!KW_CFG_WORKQ || t->cfg->wq == NULL))
        return KW_ENOTSUP;
    return KW_OK;
}

/* Put a job into the line for its frame, j->due. Lock held. */
static int admit(kw_trig_t *t, kw_trig_job_t *j)
{
    kw_trig_job_t *p;
    uint32_t most;

    /* A repeated job that posts itself gives its own place back and finds it free: only one without a place can fail. */
    if ((j->state & JOB_SEAT) != 0u)
        book(t, j, -1);
    if (t->n_jobs >= t->cfg->max_jobs)
        return KW_ENOSPC;
    p = place(t, j, &most);
    if (most + (IS_SOFT(j) ? t->n_rep_soft : t->n_rep_hard) >= (IS_SOFT(j) ? t->cfg->max_soft : t->cfg->max_hard))
        return KW_ENOSPC;
    book(t, j, 1);
    put_behind(t, j, p);
    j->state = (uint8_t)((j->state & JOB_BUSY) | JOB_LINE);
    j->trig = t;
    return KW_OK;
}

/* `frame` is a number, or with `from_now` a distance from the last frame that has started. */
static int post(kw_trig_t *t, kw_trig_job_t *j, uint32_t frame, int from_now, uint32_t *got)
{
    const kw_trig_t *o;
    uint32_t key, ahead;
    int r = check(t, j);

    if (r != KW_OK)
        return r;
    key = kw_spin_lock(&t->lock);
    if (from_now)
        frame += t->seq;
    ahead = frame - t->seq;
    o = owner(j);
    if ((o != NULL && o != t) || (j->state & (JOB_LINE | JOB_RUN | JOB_OFF)) != 0u) {
        r = KW_EBUSY;
    } else if (ahead == 0u || ahead > 0x7FFFFFFFu) {
        STAT(t->stats.late_post++);
        r = KW_ELATE;
    } else if (ahead > KW_CFG_TRIG_HORIZON) {
        r = KW_EINVAL;
    } else {
        j->due = frame;
        r = admit(t, j);
    }
    kw_spin_unlock(&t->lock, key);
    if (r == KW_OK && got != NULL)
        *got = frame;
    return r;
}

void kw_trig_job_init(kw_trig_job_t *j, const kw_trig_ent_t *e, uint16_t period, uint16_t count)
{
    memset(j, 0, sizeof(*j));
    j->e = *e;
    j->period = period;
    j->count = count;
}

int kw_trig_post(kw_trig_t *t, kw_trig_job_t *j, uint32_t frame, uint32_t *got)
{
    return post(t, j, frame, 0, got);
}

int kw_trig_post_in(kw_trig_t *t, kw_trig_job_t *j, uint32_t frames, uint32_t *got)
{
    if (frames == 0u || frames > KW_CFG_TRIG_HORIZON)
        return KW_EINVAL;
    return post(t, j, frames, 1, got);
}

int kw_trig_cancel(kw_trig_job_t *j, uint32_t *from)
{
    kw_trig_t *t;
    uint32_t key, frame, i;
    int r = KW_TRIG_REMOVED;

    for (;;) {
        t = owner(j);
        if (t == NULL) {
            kw_smp_mb();                    /* the caller may now reuse the job */
            return KW_TRIG_IDLE;
        }
        key = kw_spin_lock(&t->lock);
        if (owner(j) == t)
            break;
        kw_spin_unlock(&t->lock, key);      /* it has run and may be with another trigger by now */
    }
    if ((j->state & JOB_LINE) != 0u) {
        for (i = 0; i < 2u; i++)
            if (t->hint[i] == j)
                t->hint[i] = j->prev != NULL && j->prev->due == j->due && IS_FIRST(j->prev) == IS_FIRST(j) ? j->prev : NULL;
        take(&t->head, &t->tail, j);
    } else if ((j->state & JOB_RUN) != 0u) {
        take(&t->run[0], &t->run[1], j);
    }
    if ((j->state & (JOB_LINE | JOB_RUN | JOB_SEAT)) != 0u)
        book(t, j, -1);
    frame = j->due;
    if ((j->state & JOB_BUSY) != 0u) {      /* also if it has been posted again in the meantime */
        frame = t->seq + 1u;                /* no frame starts while the ISR stage runs */
        j->state = JOB_BUSY | JOB_OFF;
        r = KW_TRIG_RUNNING;
    } else {
        idle(j);
    }
    kw_spin_unlock(&t->lock, key);
    if (from != NULL)
        *from = frame;
    return r;
}

/* The turn of j has come. `on`: its group is in the list; else it only moves on. Lock held. */
static void begin(kw_trig_t *t, kw_trig_job_t *j, uint32_t on)
{
    take(&t->run[0], &t->run[1], j);
    if (j->period != 0u && (on == 0u || j->count != 1u)) {
        if (on != 0u && j->count != 0u)
            j->count--;
        j->state = JOB_BUSY | JOB_SEAT;
    } else {                                /* the last run. The count stays 1: 0 would mean without an end */
        book(t, j, -1);
        j->state = JOB_BUSY;
    }
}

/* What j does is done. Lock held. */
static void end(kw_trig_t *t, kw_trig_job_t *j)
{
    if ((j->state & JOB_SEAT) != 0u) {
        j->due += j->period;
        j->state = JOB_LINE;
        put_behind(t, j, place(t, j, NULL));
    } else if ((j->state & JOB_LINE) != 0u) {       /* it was posted again */
        j->state = JOB_LINE;
    } else {
        idle(j);
    }
}

/* Take the jobs of the frame that starts out of the line. Lock held. */
static void collect(kw_trig_t *t, uint32_t frame)
{
    kw_trig_job_t *j, *last = NULL;

    for (j = t->head; j != NULL && j->due == frame; j = j->next) {
        WALK();
        j->state = JOB_RUN;
        last = j;
    }
    t->run[0] = last != NULL ? t->head : NULL;
    t->run[1] = last;
    t->hint[0] = t->hint[1] = NULL;         /* they were about this frame */
    if (last == NULL)
        return;
    last->next = NULL;
    t->head = j;
    *(j != NULL ? &j->prev : &t->tail) = NULL;
}

/* Run the jobs of the frame: with `first` those with KW_TRIG_F_FIRST, else all that are left. A job goes back into the line in
 * the same hold of the lock in which the next one is taken. `groups`: those of the list, and bit 0. */
static void run_jobs(kw_trig_t *t, kw_trig_ctx_t *c, uint32_t groups, int first)
{
    kw_trig_job_t *j = NULL;
    uint32_t key, on;

    for (;;) {
        key = kw_spin_lock(&t->lock);
        if (j != NULL)
            end(t, j);
        j = t->run[0];
        if (j == NULL || (first && !IS_FIRST(j)))
            break;
        on = (groups >> (j->e.flags >> 4)) & 1u;
        begin(t, j, on);
        kw_spin_unlock(&t->lock, key);
        if (on != 0u) {
            c->job = j;
            c->ent = &j->e;
            run_hard(t, c);
        }
    }
    kw_spin_unlock(&t->lock, key);
    c->job = NULL;
    c->ent = NULL;                          /* the last job may be somebody else's memory by now */
}

/* ---- the frame --------------------------------------------------------- */
void kw_trig_fire(kw_trig_t *t)
{
    kw_trig_ctx_t c = { .trig = t, .t0 = kw_arch_cycles_local() };
    const kw_trig_set_t *set;
    uint32_t i, groups, key = kw_spin_lock(&t->lock);
    int jobs;

    c.frame = t->seq;
    if ((t->stage & STAGE_ISR) != 0u) {
        STAT(t->stats.refire++);
        kw_spin_unlock(&t->lock, key);
        miss(t, &c, KW_TRIG_MISS_REFIRE);
        return;
    }
    /* The frame is closed here, in one hold of the lock: who had the lock before is in, who gets it later is late. */
    c.frame++;
    if (t->has_next != 0u && (int32_t)(c.frame - t->next_from) >= 0) {
        t->set = t->next_set;
        t->has_next = 0;
    }
    set = t->set;                           /* the whole frame runs with this one, whatever kw_trig_set_swap() does */
    t->stage |= STAGE_ISR;
    t->t0 = c.t0;
    kw_arch_store(&t->seq, c.frame);
    collect(t, c.frame);
    jobs = t->run[0] != NULL;
    kw_spin_unlock(&t->lock, key);

    groups = 1u | (set != NULL ? set->groups : 0u);
    if (jobs)
        run_jobs(t, &c, groups, 1);
    if (set != NULL)
        for (i = 0; i < set->n_hard; i++) {
            c.ent = &set->ent[i];
            run_hard(t, &c);
        }
    if (jobs)
        run_jobs(t, &c, groups, 0);

    key = kw_spin_lock(&t->lock);
    t->stage &= (uint8_t)~STAGE_ISR;
    kw_smp_mb();                            /* kw_trig_done() takes no lock */
    kw_arch_store(&t->done, c.frame);
    kw_spin_unlock(&t->lock, key);
}

int kw_trig_set_swap(kw_trig_t *t, const kw_trig_set_t *set, uint32_t *from)
{
    uint32_t key = kw_spin_lock(&t->lock), next = t->seq + 1u;
    int busy = t->done != t->seq;

    if (busy) {
        t->next_set = set;
        t->next_from = next;
        t->has_next = 1;
    } else {                                /* no frame runs: nothing may point to the old list when this returns */
        t->set = set;
        t->has_next = 0;
    }
    kw_spin_unlock(&t->lock, key);
    if (from != NULL)
        *from = next;
    return busy;
}

KW_EXPORT_HEADER(trig, "kw/kw_trig.h");
KW_EXPORT_RULE(trig, "const " KW_EXPORT_CODES " KW_ELATE KW_CFG_TICK_HZ KW_NO_WAIT KW_FOREVER");
KW_EXPORT_RULE(trig, "const KW_TRIG_ISR KW_TRIG_SOFT KW_TRIG_WORK KW_TRIG_NOTIFY KW_TRIG_SEM KW_TRIG_F_FIRST KW_TRIG_F_RUN_LATE "
                     "KW_TRIG_REMOVED KW_TRIG_RUNNING KW_TRIG_IDLE KW_TRIG_MOD_NO_ISR KW_TRIG_MOD_NO_ATTACH");
KW_EXPORT_RULE(trig, "const KW_TRIG_MISS_DROP KW_TRIG_MISS_LATE KW_TRIG_MISS_OVERRUN KW_TRIG_MISS_SET KW_TRIG_MISS_DEADLINE "
                     "KW_TRIG_MISS_BUDGET KW_TRIG_MISS_WORK KW_TRIG_MISS_WAKE KW_TRIG_MISS_REFIRE");
/* A module that only finds a trigger hands the pointer on. One that sets up its own has memory for it: the key of
 * kw_trig_init() covers the layout. A list leads to its entries, whose functions get the context: kw_trig_set_swap(). */
KW_EXPORT_RULE(trig, "opaque kw_trig");
KW_EXPORT_RULE(trig, "nofollow kw_trig_ent kw_trig_job kw_workq");
KW_EXPORT_ATTR(trig, kw_trig_init, kw_trig_init, "uses=kw_trig,kw_trig_cfg");
KW_EXPORT(trig, kw_trig_destroy);
KW_EXPORT(trig, kw_trig_find);
KW_EXPORT(trig, kw_trig_fire);
KW_EXPORT(trig, kw_trig_frame);
KW_EXPORT(trig, kw_trig_done);
KW_EXPORT_ATTR(trig, kw_trig_set_swap, kw_trig_set_swap, "uses=kw_trig_ent,kw_trig_ctx");
/* The layout of a job holds that of its entry; what a function of it is told is only behind a pointer. */
KW_EXPORT_ATTR(trig, kw_trig_job_init, kw_trig_job_init, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_post, kw_trig_post, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_post_in, kw_trig_post_in, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_cancel, kw_trig_cancel, "uses=kw_trig_ctx");
