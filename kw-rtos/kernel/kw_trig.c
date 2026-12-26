/* kw-rtos triggers (kw/kw_trig.h).
 *
 * Each trigger has one lock, which decides what belongs to a frame; no function of a list or of a job is called with it
 * held. The list of all triggers has a lock of its own, and the two are never held together. A trigger leaves that list only
 * inside the kernel lock: who has that lock may look at a trigger of the list after the lock of the list is released.
 *
 * The posted jobs of a trigger stand in one line, sorted by frame, then KW_TRIG_F_FIRST before the others, then by the order
 * in which they came. Every job in it is due after the frame that runs. A walk along the line has the lock, so it visits a
 * job at most once, and max_jobs bounds it. kw_trig_fire() takes the jobs of its frame out: those of the ISR stage into the
 * list `run`, which is empty again when it returns, those of the soft stage to the end of the list `soft`, in the same order.
 *
 * The soft stage runs on an interrupt line that software pends (KW_CFG_TRIG_SOFT), on the core of kw_trig_fire() and less
 * urgent: a frame can start in the middle of it, and its next piece of work finds that out from the frame number. Triggers
 * wait for it in the order of their fires. One turn of a trigger covers the frames that had started when the turn began. */
#include <string.h>
#include "kw_internal.h"
#include <kw/kw_trig.h>
#include <kw/kw_export.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>               /* kw_mod_base() */
#endif
#if KW_CFG_TRIG_SOFT
#include "devicetree_facts.h"           /* the line of the soft stage */
#endif

/* Modules are compiled against these, and no option may change them. The host has pointers of another size. */
#define SIZE_IS(type, bytes) _Static_assert(sizeof(void *) != 4u || sizeof(type) == (bytes), "size of " #type)
SIZE_IS(kw_trig_ent_t, 16u);
SIZE_IS(kw_trig_ctx_t, 24u);
SIZE_IS(kw_trig_set_t, 8u);
SIZE_IS(kw_trig_job_t, 40u);
SIZE_IS(kw_trig_txn_t, 32u);
SIZE_IS(kw_trig_cfg_t, 24u);
SIZE_IS(kw_trig_stats_t, 24u);
SIZE_IS(kw_trig_t, 156u);

/* kw_trig_t.stage. While one of them is set kw_trig_t.done is behind seq, so kw_trig_destroy() refuses. */
#define STAGE_ISR  0x01u        /* kw_trig_fire() is at work */
#define STAGE_WAIT 0x02u        /* a turn of the soft stage is asked for */
#define STAGE_SOFT 0x04u        /* a turn of the soft stage is at work */

/* kw_trig_job_t.state. A job that is idle has none of these, and its field trig is NULL. */
#define JOB_LINE 0x01u          /* in the line */
#define JOB_RUN  0x02u          /* taken out of it for a frame that has started; its turn has not come */
#define JOB_BUSY 0x04u          /* its turn: what it does is being done, without the lock. With LINE or RUN: posted again */
#define JOB_SEAT 0x08u          /* with BUSY: goes back into the line by itself, and is still counted for that */
#define JOB_OFF  0x10u          /* with BUSY: cancelled */
#define JOB_MUTE 0x20u          /* with RUN: its group is not in the list of the frame */
#define JOB_WAIT 0x40u          /* with BUSY: a thread waits for its end, or did */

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

/* A test holds a thread between its first look at a job and the lock of the trigger. 0: no lock is held yet; 1: the owner was
 * read and is held (OWNER_HOLD()), and is used next. */
#ifdef KW_TRIG_SEAM_OWNER
extern void kw_trig_seam_owner(int place);
#else
#define kw_trig_seam_owner(place) ((void)0)
#endif

/* A test takes the links of a job at the first moment at which another core may. The lock of the trigger is held. */
#ifdef KW_TRIG_SEAM_FREE
extern void kw_trig_seam_free(kw_trig_job_t *j);
#else
#define kw_trig_seam_free(j) ((void)0)
#endif

#if KW_CFG_TRIG_SOFT
#define IS_SOFT(j) ((j)->e.mode == KW_TRIG_SOFT)
#else
#define IS_SOFT(j) 0            /* never posted */
#endif
/* Only the unload of a module asks what is at work. */
#if KW_CFG_MODULES
#define AT_WORK(x) ((void)(x))
#else
#define AT_WORK(x) ((void)0)
#endif
#define IS_FIRST(j) (((j)->e.flags & KW_TRIG_F_FIRST) != 0u)

static kw_spinlock_t reg_lock;          /* for the list of all triggers and for the one of the soft stage */
static kw_trig_t *reg_first;
#if KW_CFG_TRIG_SOFT
static kw_trig_t *soft_first, *soft_last;       /* triggers with STAGE_WAIT; soft_last counts only while there is a first */
static uint8_t soft_on;                 /* the line is on */
#endif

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
#if KW_CFG_TRIG_SOFT
    if (soft_on == 0u) {                    /* two callers at a time switch it on twice, which does no harm */
        if (kw_arch_irq_enable(KW_DT_TRIG_SOFT_IRQ, KW_DT_TRIG_SOFT_IRQ_PRIO) != KW_OK)
            return KW_EINVAL;
        soft_on = 1;
    }
#endif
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

/* Kernel lock held. */
static void reg_remove(const kw_trig_t *t)
{
    kw_trig_t **p;

    kw_raw_lock(&reg_lock);
    p = reg_find(t);
    if (*p != NULL)
        *p = t->reg_next;
    kw_raw_unlock(&reg_lock);
}

/* All of it is one hold of the kernel lock: nobody else takes the trigger out of the list between the look and the end, and
 * evt.nwait, which changes only inside that lock, counts a thread until its last access to *t. */
int kw_trig_destroy(kw_trig_t *t)
{
    kw_key_t k = kw_lock();
    int r;

    kw_raw_lock(&reg_lock);
    r = t != NULL && *reg_find(t) != NULL ? KW_OK : KW_EINVAL;
    kw_raw_unlock(&reg_lock);
    if (r == KW_OK) {                       /* before that nothing looks into *t */
        kw_raw_lock(&t->lock);
        if (t->n_jobs != 0u || t->done != t->seq || kw_nwait(&t->evt.nwait) != 0u)
            r = KW_EBUSY;
        kw_raw_unlock(&t->lock);
    }
    if (r == KW_OK)
        reg_remove(t);
    kw_unlock(k);
    return r;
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

/* ---- threads that wait -------------------------------------------------- */
/* They are on the queue of t->evt and counted in its nwait, by the rules of kw_internal.h for an object with the lock t->lock.
 * wait_opt says for what a thread waits, wait_bits which one: the end of a frame, or that of a run of a job. */
#define FOR_FRAME 0u
#define FOR_JOB   1u
_Static_assert(FOR_FRAME != KW_WAIT_WRITER && FOR_JOB != KW_WAIT_WRITER, "wait_opt of a trigger looks like that of a lock");
#define JOB_TAG(j) ((uint32_t)(uintptr_t)(j))

/* Wake who waits for the run of j that has ended, or with NULL for a frame up to t->done. Kernel lock and t->lock held. */
static void wake(kw_trig_t *t, const kw_trig_job_t *j)
{
    kw_node_t *n = t->evt.waitq.next;

    while (n != &t->evt.waitq) {
        kw_thread_t *th = KW_CONTAINER(n, kw_thread_t, node);

        n = n->next;
        if (j != NULL ? th->wait_opt == FOR_JOB && th->wait_bits == JOB_TAG(j)
                      : th->wait_opt == FOR_FRAME && (int32_t)(t->done - th->wait_bits) >= 0)
            kw_unblock(th, KW_OK);
    }
}

/* Leaves the slow path: at once if `met`, else when woken. */
static int wait_for(kw_trig_t *t, kw_key_t key, int met, uint8_t what, uint32_t which, uint32_t timeout)
{
    kw_thread_t *cur;
    int r = met ? KW_OK : timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;

    if (met || timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&t->lock, &t->evt.nwait);
        kw_unlock(key);
        return r;
    }
    cur = kw_current();
    cur->wait_opt = what;
    cur->wait_bits = which;
    kw_wait_prepare(&t->evt.waitq, timeout);
    return kw_wait_finish(key, &t->lock, &t->evt.nwait);
}

int kw_trig_wait(kw_trig_t *t, uint32_t frame, uint32_t timeout)
{
    kw_key_t key;

    if ((int32_t)(kw_trig_done(t) - frame) >= 0)
        return KW_OK;
    key = kw_lock();
    kw_slow_enter(&t->lock, &t->evt.nwait);
    return wait_for(t, key, (int32_t)(t->done - frame) >= 0, FOR_FRAME, frame, timeout);
}

/* `stage` of t has ended, and so has every frame that has started, unless soft work is left. Then only the end of a turn of the
 * soft stage says something: the frames up to `turn` have ended.
 * The frame number is written in the same hold of the lock in which the flag goes: until then nobody destroys the trigger. If a
 * thread waits, that hold is inside the kernel lock, so that a thread which finds the number there and destroys the trigger
 * comes after the last access. */
static void stage_end(kw_trig_t *t, uint32_t stage, uint32_t turn)
{
    uint32_t key = kw_spin_lock(&t->lock), n = t->done;
    kw_key_t k = 0;
    int waited = kw_nwait(&t->evt.nwait) != 0u, ask = 0;

    if (waited) {
        kw_spin_unlock(&t->lock, key);
        k = kw_lock();
        kw_raw_lock(&t->lock);
        n = t->done;
    }
    t->stage &= (uint8_t)~stage;
#if KW_CFG_TRIG_SOFT
    if (stage == STAGE_ISR && (t->stage & STAGE_WAIT) == 0u && (t->soft[0] != NULL || t->soft_set[1].set != NULL)) {
        t->stage |= STAGE_WAIT;
        ask = 1;
    }
#endif
    if ((t->stage & (STAGE_WAIT | STAGE_SOFT)) == 0u)
        n = t->seq - ((t->stage & STAGE_ISR) != 0u);
    else if (stage == STAGE_SOFT)
        n = turn;
    if (n != t->done) {
        kw_smp_mb();                        /* kw_trig_done() takes no lock */
        kw_arch_store(&t->done, n);
        if (waited)
            wake(t, NULL);
    }
    if (waited) {
        kw_raw_unlock(&t->lock);
        kw_unlock(k);
    } else {
        kw_spin_unlock(&t->lock, key);
    }
#if KW_CFG_TRIG_SOFT
    if (ask) {
        key = kw_spin_lock(&reg_lock);
        t->soft_next = NULL;
        *(soft_first != NULL ? &soft_last->soft_next : &soft_first) = t;
        soft_last = t;
        kw_spin_unlock(&reg_lock, key);
        kw_arch_irq_pend(KW_DT_TRIG_SOFT_IRQ);
    }
#endif
    (void)ask;
}

/* ---- entries ----------------------------------------------------------- */
/* The function of c->ent. No lock held. */
static void call(kw_trig_t *t, const kw_trig_ctx_t *c)
{
#if KW_CFG_TRIG_STATS
    void (*fn)(const kw_trig_ctx_t *, void *) = c->ent->fn;
    uint32_t key, n = kw_arch_cycles_local();

    fn(c, c->ent->arg);
    n = kw_arch_cycles_local() - n;
    if (n > t->stats.fn_max) {
        key = kw_spin_lock(&t->lock);       /* a frame may start here and have a longer one */
        if (n > t->stats.fn_max) {
            t->stats.fn_max = n;
            t->stats.fn = (const void *)(uintptr_t)fn;
        }
        kw_spin_unlock(&t->lock, key);
    }
#else
    (void)t;
    c->ent->fn(c, c->ent->arg);
#endif
}

/* One entry of the ISR stage, c->ent. No lock held. */
static void run_hard(kw_trig_t *t, const kw_trig_ctx_t *c)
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
        call(t, c);
        break;
    }
}

/* ---- jobs -------------------------------------------------------------- */
/* The trigger of a job tells which lock guards the job, so it is read without one: a single word. */
static kw_trig_t *owner(const kw_trig_job_t *j)
{
    return *(kw_trig_t *const volatile *)&j->trig;
}

/* The links of j are the caller's as soon as another core sees this state (links_free()): what the kernel reads and writes of
 * them comes before. */
static void set_free(kw_trig_job_t *j, uint8_t state)
{
    kw_smp_mb();
    *(volatile uint8_t *)&j->state = state;
    kw_trig_seam_free(j);
}

/* The last access to a job: its memory is the caller's from then on. Its links may be so already, when it was put into a bundle
 * while its function ran, and are left alone. */
static void idle(kw_trig_job_t *j)
{
    set_free(j, 0);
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

/* Put a chain of jobs, from a to z, behind p into the list with these ends; NULL: to the front. */
static void splice(kw_trig_job_t **first, kw_trig_job_t **last, kw_trig_job_t *a, kw_trig_job_t *z, kw_trig_job_t *p)
{
    kw_trig_job_t *q = p != NULL ? p->next : *first;

    a->prev = p;
    z->next = q;
    *(p != NULL ? &p->next : first) = a;
    *(q != NULL ? &q->prev : last) = z;
}

static void put(kw_trig_job_t **first, kw_trig_job_t **last, kw_trig_job_t *j, kw_trig_job_t *p)
{
    splice(first, last, j, j, p);
}

static void put_in_line(kw_trig_t *t, kw_trig_job_t *j, kw_trig_job_t *p)
{
    put(&t->head, &t->tail, j, p);
    if (j->due == t->seq + 1u)
        t->hint[IS_FIRST(j)] = j;
}

/* The place of j in the list `soft`, as place() says it. j is for the frame whose ISR stage runs, the last one in there. */
static kw_trig_job_t *place_now(const kw_trig_t *t, const kw_trig_job_t *j, uint32_t *most)
{
    kw_trig_job_t *p = t->soft[1], *q;

    *most = 0;
    for (q = p; q != NULL && q->due == j->due; q = q->prev) {
        WALK();
        *most += q->period == 0u;
        if (!in_front(q, j))
            p = q->prev;
    }
    return p;
}

/* Bit n: jobs of group n run in the frame that has started last. */
static uint32_t groups_on(const kw_trig_t *t)
{
    return 1u | (t->set != NULL ? t->set->groups : 0u);
}

static int group_on(const kw_trig_job_t *j, uint32_t groups)
{
    return (groups >> (j->e.flags >> 4) & 1u) != 0u;
}

/* The new state of a job that is put into the line, or that waits for its turn. What it does at this moment, and who waits for
 * that, stays. */
static uint8_t state_line(const kw_trig_job_t *j)
{
    return (uint8_t)((j->state & (JOB_BUSY | JOB_WAIT)) | JOB_LINE);
}

static uint8_t state_run(const kw_trig_job_t *j, uint32_t groups)
{
    return (uint8_t)((j->state & (JOB_BUSY | JOB_WAIT)) | JOB_RUN | (group_on(j, groups) ? 0u : JOB_MUTE));
}

/* Take j out of the list with these ends. A job that is in no list leads to no other one, whose memory may be gone: intact(). */
static void take(kw_trig_job_t **first, kw_trig_job_t **last, kw_trig_job_t *j)
{
    *(j->prev != NULL ? &j->prev->next : first) = j->next;
    *(j->next != NULL ? &j->next->prev : last) = j->prev;
    j->next = NULL;
}

/* The same for one that waits for its turn. */
static void take_out(kw_trig_t *t, kw_trig_job_t *j)
{
    kw_trig_job_t **q = IS_SOFT(j) ? t->soft : t->run;

    take(&q[0], &q[1], j);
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
#if KW_CFG_MODULES
    if ((((t->cfg->flags & KW_TRIG_MOD_NO_ISR) != 0u && j->e.mode == KW_TRIG_ISR) ||
         ((t->cfg->flags & KW_TRIG_MOD_NO_ATTACH) != 0u && period != 0u && j->count == 0u)) &&
        (kw_mod_base((const void *)(uintptr_t)j->e.fn) != NULL || kw_mod_base(j) != NULL))
        return KW_EPERM;
#endif
    return KW_OK;
}

/* Put a job into the line for its frame, j->due, or into the list of the soft stage if that is the frame whose ISR stage runs.
 * Lock held. */
static int admit(kw_trig_t *t, kw_trig_job_t *j)
{
    int now = IS_SOFT(j) && j->due == t->seq, seat = (j->state & JOB_SEAT) != 0u;
    kw_trig_job_t *p = NULL;
    uint32_t most = 0, n;

    if (seat)                               /* a repeated job that is posted again gives its own place back first */
        book(t, j, -1);
    if (t->n_jobs < t->cfg->max_jobs) {
        if (!now || j->period != 0u)
            p = place(t, j, &most);
        if (now) {
            p = place_now(t, j, &n);
            most = n > most ? n : most;
        }
        if (most + (IS_SOFT(j) ? t->n_rep_soft : t->n_rep_hard) < (IS_SOFT(j) ? t->cfg->max_soft : t->cfg->max_hard)) {
            book(t, j, 1);
            if (now) {
                put(&t->soft[0], &t->soft[1], j, p);
                j->state = state_run(j, groups_on(t));
            } else {
                put_in_line(t, j, p);
                j->state = state_line(j);
            }
            j->trig = t;
            return KW_OK;
        }
    }
    if (seat)
        book(t, j, 1);
    return KW_ENOSPC;
}

/* `frame` is a number, or with `from_now` a distance from the last frame that has started. */
static int post(kw_trig_t *t, kw_trig_job_t *j, uint32_t frame, int from_now, uint32_t *got)
{
    const kw_trig_t *o;
    uint32_t key, ahead, due;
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
    } else if (ahead > 0x7FFFFFFFu || (ahead == 0u && !(IS_SOFT(j) && (t->stage & STAGE_ISR) != 0u))) {
        STAT(t->stats.late_post++);
        r = KW_ELATE;
    } else if (ahead > KW_CFG_TRIG_HORIZON) {
        r = KW_EINVAL;
    } else {
        due = j->due;
        j->due = frame;
        r = admit(t, j);
        if (r != KW_OK)
            j->due = due;                   /* it may run now, and go on from there */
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

/* Take back a job that is not idle, and store in *from the first frame without it. Lock held. */
static int withdraw(kw_trig_t *t, kw_trig_job_t *j, uint32_t *from)
{
    if ((j->state & JOB_LINE) != 0u) {
        kw_trig_job_t **hint = &t->hint[IS_FIRST(j)];           /* the other one is about jobs of the other kind */

        if (*hint == j)
            *hint = j->prev != NULL && j->prev->due == j->due && IS_FIRST(j->prev) == IS_FIRST(j) ? j->prev : NULL;
        take(&t->head, &t->tail, j);
    } else if ((j->state & JOB_RUN) != 0u) {
        take_out(t, j);
    }
    if ((j->state & (JOB_LINE | JOB_RUN | JOB_SEAT)) != 0u)
        book(t, j, -1);
    if ((j->state & JOB_BUSY) != 0u) {      /* also if it has been posted again in the meantime */
        *from = (IS_SOFT(j) ? t->soft_set[0].frame : t->seq) + 1u;      /* no frame starts while the ISR stage runs */
        j->state = (uint8_t)((j->state & JOB_WAIT) | JOB_BUSY | JOB_OFF);
        return KW_TRIG_RUNNING;
    }
    *from = j->due;
    idle(j);
    return KW_TRIG_REMOVED;
}

/* The trigger of a job may go while a call that is given only the job looks at it: kw_trig_destroy() lets it go when the job has
 * ended, and kw_trig_purge_range() makes the job idle before the memory of a module goes. Both do so inside the kernel lock.
 * Between reading the owner and the last access to it, its lock included, a call therefore holds the kernel lock. On one core
 * masked interrupts do the same. */
#if KW_CFG_NUM_CORES > 1
#define OWNER_HOLD()    kw_lock()
#define OWNER_LET(key)  kw_unlock(key)
#else
#define OWNER_HOLD()    kw_irq_lock()
#define OWNER_LET(key)  kw_irq_unlock(key)
#endif

int kw_trig_cancel(kw_trig_job_t *j, uint32_t *from)
{
    kw_trig_t *t;
    kw_key_t key;
    uint32_t frame;
    int r;

    for (;;) {
        if (owner(j) == NULL) {
            kw_smp_mb();                    /* the caller may now reuse the job */
            return KW_TRIG_IDLE;
        }
        kw_trig_seam_owner(0);
        key = OWNER_HOLD();
        t = owner(j);
        if (t != NULL) {
            kw_trig_seam_owner(1);
            kw_raw_lock(&t->lock);
            if (owner(j) == t)
                break;
            kw_raw_unlock(&t->lock);        /* it has run and may be with another trigger by now */
        }
        OWNER_LET(key);
    }
    r = withdraw(t, j, &frame);
    kw_raw_unlock(&t->lock);
    OWNER_LET(key);
    if (from != NULL)
        *from = frame;
    return r;
}

int kw_trig_job_wait(kw_trig_job_t *j, uint32_t timeout)
{
    kw_trig_t *t;
    kw_key_t key;
    int busy;

    for (;;) {
        if (owner(j) == NULL) {
            kw_smp_mb();                    /* the caller may now reuse the job */
            return KW_OK;
        }
        kw_trig_seam_owner(0);
        key = kw_lock();                    /* before the owner is read, as in kw_trig_cancel() */
        t = owner(j);
        if (t != NULL) {
            kw_slow_enter(&t->lock, &t->evt.nwait);
            if (owner(j) == t)
                break;
            kw_slow_leave(&t->lock, &t->evt.nwait);
        }
        kw_unlock(key);
    }
    busy = (j->state & JOB_BUSY) != 0u;
    if (busy)
        j->state |= JOB_WAIT;
    return wait_for(t, key, !busy, FOR_JOB, JOB_TAG(j), timeout);
}

/* The turn of j has come. If its group is off it only moves on. Lock held. */
static void begin(kw_trig_t *t, kw_trig_job_t *j)
{
    int on = (j->state & JOB_MUTE) == 0u;

    take_out(t, j);
    AT_WORK(t->busy[IS_SOFT(j)] = j);
    if (j->period != 0u && (!on || j->count != 1u)) {
        if (on && j->count != 0u)
            j->count--;
        j->state = JOB_BUSY | JOB_SEAT;
    } else {                                /* the last run. The count stays 1: 0 would mean without an end */
        book(t, j, -1);
        set_free(j, JOB_BUSY);
    }
}

/* The next frame of a repeated job. The frames that have started meanwhile are lost, and count as runs: a job never lags
 * behind its period. If its group is off they are no runs. Which list each of them had is not kept: the last one, which is
 * t->set as long as a stage runs, stands for all. 0: there is no run left. */
static int move_on(const kw_trig_t *t, kw_trig_job_t *j)
{
    uint32_t n, late;

    j->due += j->period;
    late = t->seq - j->due;
    if (!IS_SOFT(j) || late > 0x7FFFFFFFu)
        return 1;                           /* always for the ISR stage: no frame starts while that runs */
    n = late / j->period + 1u;
    if (!group_on(j, groups_on(t))) {
        j->due += n * j->period;
        return 1;
    }
    if (j->count != 0u && n >= j->count) {
        j->missed = (uint16_t)(j->missed + j->count);
        j->count = 1;
        return 0;
    }
    if (j->count != 0u)
        j->count = (uint16_t)(j->count - n);
    j->missed = (uint16_t)(j->missed + n);
    j->due += n * j->period;
    return 1;
}

/* What j does is done. Lock held. */
static void end(kw_trig_t *t, kw_trig_job_t *j)
{
    AT_WORK(t->busy[IS_SOFT(j)] = NULL);
    if ((j->state & JOB_SEAT) != 0u && move_on(t, j)) {
        j->state = JOB_LINE;
        put_in_line(t, j, place(t, j, NULL));
    } else if ((j->state & (JOB_LINE | JOB_RUN)) != 0u) {   /* it was posted again */
        j->state &= (uint8_t)~(JOB_BUSY | JOB_WAIT);
    } else {
        if ((j->state & JOB_SEAT) != 0u)
            book(t, j, -1);
        idle(j);
    }
}

/* The same without the lock, which is held on return. */
static uint32_t finish(kw_trig_t *t, kw_trig_job_t *j)
{
    uint32_t key = kw_spin_lock(&t->lock);
    kw_key_t k;

    if ((j->state & JOB_WAIT) == 0u) {
        end(t, j);
        return key;
    }
    kw_spin_unlock(&t->lock, key);          /* a thread waits: the order of the locks is the kernel's first */
    k = kw_lock();
    kw_raw_lock(&t->lock);
    end(t, j);
    wake(t, j);                             /* takes no look at *j, which may be idle */
    kw_raw_unlock(&t->lock);
    kw_unlock(k);
    return kw_spin_lock(&t->lock);
}

/* Take the jobs of the frame that starts out of the line. Lock held. */
static void collect(kw_trig_t *t, uint32_t frame)
{
    uint32_t groups = groups_on(t);
    kw_trig_job_t *j;

    t->hint[0] = t->hint[1] = NULL;         /* they were about this frame */
    j = t->head;
    if (j == NULL || j->due != frame)
        return;
    do {
        kw_trig_job_t *next = j->next, **q = IS_SOFT(j) ? t->soft : t->run;

        WALK();
        j->state = state_run(j, groups);
        put(&q[0], &q[1], j, q[1]);
        j = next;
    } while (j != NULL && j->due == frame);
    t->head = j;
    *(j != NULL ? &j->prev : &t->tail) = NULL;
}

/* Run the jobs of the ISR stage: with `first` those with KW_TRIG_F_FIRST, else all that are left. A job goes back into the line
 * in the same hold of the lock in which the next one is taken. */
static void run_jobs(kw_trig_t *t, kw_trig_ctx_t *c, int first)
{
    uint32_t key = kw_spin_lock(&t->lock);
    kw_trig_job_t *j;

    while ((j = t->run[0]) != NULL && (!first || IS_FIRST(j))) {
        int on = (j->state & JOB_MUTE) == 0u;

        begin(t, j);
        kw_spin_unlock(&t->lock, key);
        if (on) {
            c->job = j;
            c->ent = &j->e;
            run_hard(t, c);
        }
        key = finish(t, j);
    }
    kw_spin_unlock(&t->lock, key);
    c->job = NULL;
    c->ent = NULL;                          /* the last job may be somebody else's memory by now */
}

#if KW_CFG_TRIG_SOFT
/* ---- the soft stage ---------------------------------------------------- */
/* A test lets a frame start wherever the soft stage does not hold the lock. */
#ifdef KW_TRIG_SEAM
extern void kw_trig_seam(void);
#else
#define kw_trig_seam() ((void)0)
#endif

/* Whether the work of c->frame may start now: 0, or the reason why it is late. Fills in c->late and c->t0. */
static int lateness(const kw_trig_t *t, kw_trig_ctx_t *c)
{
    c->t0 = kw_arch_load(&t->t0);           /* before the frame number: kw_trig_fire() comes in on this core and stores t0 first,
                                             * so a frame that starts between the two loads shows in `late` and cannot lend its
                                             * t0 to the deadline of the frame before */
    c->late = kw_arch_load(&t->seq) - c->frame;
    if (c->late != 0u) {
        c->t0 = kw_arch_load(&t->t0);       /* of the last fire, as kw_trig_ctx_t says */
        return KW_TRIG_MISS_DROP;
    }
    if (t->cfg->soft_deadline != 0u && kw_arch_cycles_local() - c->t0 > t->cfg->soft_deadline)
        return KW_TRIG_MISS_DEADLINE;
    return 0;
}

static void drop(kw_trig_t *t, const kw_trig_ctx_t *c, int reason, uint32_t n)
{
#if KW_CFG_TRIG_STATS
    uint32_t key = kw_spin_lock(&t->lock);

    t->stats.dropped = (uint16_t)(t->stats.dropped + n);
    kw_spin_unlock(&t->lock, key);
#endif
    (void)n;
    miss(t, c, reason);
}

/* The SOFT entries of the list of a frame, c->frame. */
static void run_soft_set(kw_trig_t *t, kw_trig_ctx_t *c, const kw_trig_set_t *set)
{
    uint32_t i;

    for (i = 0; i < set->n_soft; i++) {
        int why = lateness(t, c);

        if (why == KW_TRIG_MISS_DROP && i == 0u) {
            drop(t, c, KW_TRIG_MISS_SET, set->n_soft);
            return;
        }
        c->ent = &set->ent[set->n_hard + i];
        if (why != 0)
            drop(t, c, why, 1);
        else
            call(t, c);
        c->ent = NULL;
        kw_trig_seam();
    }
}

/* One turn of a trigger. */
static void soft_turn(kw_trig_t *t)
{
    kw_trig_ctx_t c = { .trig = t };
    uint32_t key = kw_spin_lock(&t->lock), t0 = t->t0, turn;

    t->stage = (uint8_t)((t->stage & ~STAGE_WAIT) | STAGE_SOFT);
    turn = t->seq - ((t->stage & STAGE_ISR) != 0u);
    for (;;) {
        kw_trig_job_t *j = t->soft[0];
        const kw_trig_set_t *set = t->soft_set[1].set;
        int why, run, on;

        if (j != NULL && (int32_t)(j->due - turn) > 0)
            j = NULL;                       /* the rest came later: another trigger may be first */
        c.frame = t->soft_set[1].frame;
        if (set != NULL && (int32_t)(c.frame - turn) <= 0 &&
            (j == NULL || (int32_t)(j->due - c.frame) > 0 || (j->due == c.frame && !IS_FIRST(j)))) {
            t->soft_set[0] = t->soft_set[1];
            t->soft_set[1].set = NULL;
            kw_spin_unlock(&t->lock, key);
            kw_trig_seam();
            run_soft_set(t, &c, set);
            key = kw_spin_lock(&t->lock);
            AT_WORK(t->soft_set[0].set = NULL);
            continue;
        }
        if (j == NULL)
            break;
        c.frame = t->soft_set[0].frame = j->due;        /* the job may get another frame while it runs */
        on = (j->state & JOB_MUTE) == 0u;
        why = on ? lateness(t, &c) : 0;
        run = on && (why == 0 || ((j->e.flags & KW_TRIG_F_RUN_LATE) != 0u && c.late <= 1u));
        begin(t, j);
        if (on && !run)
            j->missed++;
        kw_spin_unlock(&t->lock, key);
        kw_trig_seam();
        c.job = j;
        c.ent = &j->e;
        if (run) {
            if (why != 0)
                miss(t, &c, why == KW_TRIG_MISS_DROP ? KW_TRIG_MISS_LATE : why);
            call(t, &c);
        } else if (on) {
            drop(t, &c, why, 1);
        }
        kw_trig_seam();
        key = finish(t, j);
        c.job = NULL;
        c.ent = NULL;
    }
    kw_spin_unlock(&t->lock, key);
    kw_trig_seam();
#if KW_CFG_TRIG_STATS
    t0 = kw_arch_cycles_local() - t0;
    if (t0 > t->stats.soft_end_max)
        t->stats.soft_end_max = t0;
#endif
    (void)t0;
    stage_end(t, STAGE_SOFT, turn);
}

void kw_trig_soft_run(void)
{
    for (;;) {
        uint32_t key = kw_spin_lock(&reg_lock);
        kw_trig_t *t = soft_first;

        if (t != NULL)
            soft_first = t->soft_next;
        kw_spin_unlock(&reg_lock, key);
        if (t == NULL)
            return;
        soft_turn(t);
    }
}
#endif /* KW_CFG_TRIG_SOFT */

/* A replacement for the next frame counts at once if no frame runs: the old list is free, and nobody looks at what t->set
 * points to. Lock held. */
static int replaced(const kw_trig_t *t)
{
    return t->has_next != 0u && t->done == t->seq && t->next_from == t->seq + 1u;
}

/* Whatever comes later must not bring the old list back. Lock held. */
static void settle(kw_trig_t *t)
{
    if (replaced(t)) {
        t->set = t->next_set;
        t->next_set = NULL;
        t->has_next = 0;
    }
}

#if KW_CFG_MODULES
/* ---- unload of a module ------------------------------------------------- */
static int set_in(const kw_trig_set_t *set, uintptr_t lo, uintptr_t hi)
{
    return set != NULL && (KW_IN_RANGE(set) || KW_IN_RANGE(set->ent));
}

/* Take out of t what lies in the range. Returns the number of jobs, or -1 if something of the range is at work, and sets *gone
 * if t itself lies there and nothing in it is left. Kernel lock held. */
static int purge(kw_trig_t *t, uintptr_t lo, uintptr_t hi, int *gone)
{
    int own = KW_IN_RANGE(t) || KW_IN_RANGE(t->cfg), at_work, n = 0;
    kw_trig_job_t *from[5], *j, *next;
    uint32_t i, frame;

    kw_raw_lock(&t->lock);
    at_work = own && t->stage != 0u;
    own = own && !at_work;
    from[0] = t->head;
    from[1] = t->run[0];
    from[2] = t->soft[0];
    from[3] = t->busy[0];                   /* these two are in no list, or in one because they were posted again */
    from[4] = t->busy[1];
    for (i = 0; i < 5u; i++)
        for (j = from[i]; j != NULL; j = next) {
            next = i < 3u ? j->next : NULL;
            WALK();
            if (!own && !KW_IN_RANGE(j) && !KW_IN_RANGE(j->e.fn) && !KW_IN_RANGE(j->e.arg))
                continue;
            if (withdraw(t, j, &frame) == KW_TRIG_RUNNING)
                at_work = 1;
            else
                n++;
        }
    if (t->has_next != 0u && set_in(t->next_set, lo, hi))
        t->next_set = NULL;                 /* the list before it still ends in that frame */
    if (set_in(t->soft_set[1].set, lo, hi))
        t->soft_set[1].set = NULL;          /* it has not begun */
    if (set_in(t->soft_set[0].set, lo, hi))
        at_work = 1;
    if (!replaced(t) && set_in(t->set, lo, hi)) {
        if ((t->stage & STAGE_ISR) != 0u)
            at_work = 1;                    /* it stays, else the next call could not see that it is in use */
        else
            t->set = NULL;
    }
    kw_raw_unlock(&t->lock);
    *gone = own;
    return at_work ? -1 : n;
}

int kw_trig_purge_range(uintptr_t lo, uintptr_t hi)
{
    const kw_trig_t *last = NULL;
    int n = 0, at_work = 0;

    for (;;) {                              /* the locks are free between two triggers */
        kw_key_t key = kw_lock();
        kw_trig_t *t;
        int r, gone;

        kw_raw_lock(&reg_lock);
        t = *reg_find(last);
        t = t != NULL ? t->reg_next : reg_first;        /* `last` was taken out meanwhile: once more from the start */
        kw_raw_unlock(&reg_lock);
        if (t == NULL) {
            kw_unlock(key);
            return at_work ? -1 : n;
        }
        r = purge(t, lo, hi, &gone);
        if (gone)
            reg_remove(t);
        kw_unlock(key);
        last = t;
        if (r < 0)
            at_work = 1;
        else
            n += r;
    }
}
#endif /* KW_CFG_MODULES */

/* ---- the frame --------------------------------------------------------- */
void kw_trig_fire(kw_trig_t *t)
{
    kw_trig_ctx_t c = { .trig = t, .t0 = kw_arch_cycles_local() };
    const kw_trig_set_t *set;
    uint32_t i, took, key = kw_spin_lock(&t->lock);
    int jobs;
#if KW_CFG_TRIG_SOFT
    const kw_trig_set_t *lost = NULL;
    uint32_t lost_frame = 0;
    int overrun;
#endif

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
#if KW_CFG_TRIG_SOFT
    overrun = t->stage != 0u;
    if (overrun)
        STAT(t->stats.overrun++);
    if (set != NULL && set->n_soft != 0u) {
        lost = t->soft_set[1].set;          /* of an earlier frame, whose turn has not come */
        lost_frame = t->soft_set[1].frame;
        if (lost != NULL)
            STAT(t->stats.dropped = (uint16_t)(t->stats.dropped + lost->n_soft));
        t->soft_set[1].set = set;
        t->soft_set[1].frame = c.frame;
    }
#endif
    t->stage |= STAGE_ISR;
    kw_arch_store(&t->t0, c.t0);
    kw_arch_store(&t->seq, c.frame);
    collect(t, c.frame);
    jobs = t->run[0] != NULL;
    kw_spin_unlock(&t->lock, key);

    if (jobs)
        run_jobs(t, &c, 1);
    if (set != NULL)
        for (i = 0; i < set->n_hard; i++) {
            c.ent = &set->ent[i];
            run_hard(t, &c);
        }
    if (jobs)
        run_jobs(t, &c, 0);
    c.ent = NULL;

    if (KW_CFG_TRIG_STATS || t->cfg->isr_budget != 0u) {
        took = kw_arch_cycles_local() - c.t0;
#if KW_CFG_TRIG_STATS
        if (took > t->stats.isr_max)
            t->stats.isr_max = took;
#endif
        if (t->cfg->isr_budget != 0u && took > t->cfg->isr_budget)
            miss(t, &c, KW_TRIG_MISS_BUDGET);
    }
#if KW_CFG_TRIG_SOFT
    if (overrun) {                          /* these two are about earlier frames */
        c.late = 1;
        c.frame--;
        miss(t, &c, KW_TRIG_MISS_OVERRUN);
        c.frame++;
    }
    if (lost != NULL) {
        c.late = c.frame - lost_frame;
        c.frame = lost_frame;
        miss(t, &c, KW_TRIG_MISS_SET);
    }
#endif
    stage_end(t, STAGE_ISR, 0);
}

/* Whether the list of the frame that runs ends with this frame. Then a caller has been told that its memory is free after it, so
 * a replacement for a later frame, which would keep it in use, is refused. Lock held. */
static int ends_now(const kw_trig_t *t)
{
    return t->has_next != 0u && t->done != t->seq && t->next_from == t->seq + 1u;
}

/* Replace the standing list in `frame`, which has not started. Lock held. */
static void replace(kw_trig_t *t, const kw_trig_set_t *set, uint32_t frame)
{
    settle(t);                              /* one that is in force already is not taken back */
    t->next_set = set;
    t->next_from = frame;
    t->has_next = 1;
    settle(t);
}

int kw_trig_set_swap(kw_trig_t *t, const kw_trig_set_t *set, uint32_t *from)
{
    uint32_t key = kw_spin_lock(&t->lock), next = t->seq + 1u;
    int busy = t->done != t->seq;

    replace(t, set, next);
    kw_spin_unlock(&t->lock, key);
    if (from != NULL)
        *from = next;
    return busy;
}

/* ---- bundles ----------------------------------------------------------- */
/* The jobs of a bundle are chained by their own links, in the order of the line: it is put there in two pieces. The first job of
 * a piece points back to itself, which no job does that is in a list of the trigger, was taken out of one or was prepared again.
 * A job that the kernel may put into the line by itself (JOB_SEAT) cannot be in a bundle, because that would use the same links. */

/* Whether nobody but the caller uses the links of j. It can be asked without the lock: only a call that posts j makes it false.
 * The other half is set_free(): who writes the links after this has a barrier in between. */
static int links_free(const kw_trig_t *t, const kw_trig_job_t *j)
{
    const kw_trig_t *o = owner(j);

    return o == NULL || (o == t && (*(const volatile uint8_t *)&j->state & ~(JOB_BUSY | JOB_WAIT)) == 0u);
}

/* Whether j is in a list of a trigger. Asked without the lock, so it is about a moment ago. */
static int listed(const kw_trig_job_t *j)
{
    return (*(const volatile uint8_t *)&j->state & (JOB_LINE | JOB_RUN)) != 0u;
}

/* Look for the place of a bundle in a list that is sorted like the line, in one walk.
 *   whole   the bundle has repeated jobs, which count in every frame
 *   at      gets the jobs behind which its jobs without and with KW_TRIG_F_FIRST go; NULL: to the front
 *   once    for each stage how many jobs the bundle has that run once
 *   most    is raised to the number of such jobs in `frame`, those of the bundle included, or with `whole` in the fullest frame */
static void survey(kw_trig_job_t *q, kw_trig_job_t *last, uint32_t frame, int whole, kw_trig_job_t *at[2],
                   const uint32_t once[2], uint32_t most[2])
{
    uint32_t n[2] = { 0, 0 }, s;

    at[0] = at[1] = NULL;
    if (!whole && last != NULL && (int32_t)(last->due - frame) < 0) {
        at[0] = at[1] = last;
        return;
    }
    for (; q != NULL; q = q->next) {
        int32_t d = (int32_t)(q->due - frame);

        if (d > 0 && !whole)
            break;
        WALK();
        if (d <= 0) {
            at[0] = q;
            if (d < 0 || IS_FIRST(q))
                at[1] = q;
        }
        if (q->prev == NULL || q->prev->due != q->due)
            for (s = 0; s < 2u; s++)
                n[s] = d == 0 ? once[s] : 0u;
        s = IS_SOFT(q);
        if (q->period == 0u && (d == 0 || whole) && ++n[s] > most[s])
            most[s] = n[s];
    }
}

/* The chains of a bundle are as kw_trig_txn_add() left them, and each job may be posted. If another call has posted one since then,
 * the walk stops there and never leaves the bundle: while the job is in a list its state says so; when it was taken out it leads
 * to no other job, see take(); and if it is the first or the only one, it has lost the mark of the first job. Lock held. */
static int intact(const kw_trig_t *t, const kw_trig_txn_t *x)
{
    uint32_t i;

    for (i = 0; i < 2u; i++) {
        const kw_trig_job_t *j = x->h[i], *p = j;

        for (; j != NULL; p = j, j = j->next) {
            WALK();
            if (j->prev != p || !links_free(t, j))
                return 0;
        }
        if (p != x->tl[i])
            return 0;
    }
    return 1;
}

/* Post all jobs of a bundle, or none. With `now` it is for the soft stage of the frame whose ISR stage runs. Lock held. */
static int admit_all(kw_trig_t *t, const kw_trig_txn_t *x, uint32_t frame, int now)
{
    kw_trig_job_t *at[2], *j, **first = now ? &t->soft[0] : &t->head, **last = now ? &t->soft[1] : &t->tail;
    uint32_t once[2] = { (uint32_t)x->n_hard - x->n_rep_hard, (uint32_t)x->n_soft - x->n_rep_soft };
    uint32_t most[2] = { once[0], once[1] }, n = (uint32_t)x->n_hard + x->n_soft, i;
    int whole = x->n_rep_hard + x->n_rep_soft != 0;

    if (n == 0u)
        return KW_OK;
    if (t->n_jobs + n > t->cfg->max_jobs)
        return KW_ENOSPC;
    if (!now || whole)
        survey(t->head, t->tail, frame, whole, at, once, most);
    if (now)
        survey(t->soft[0], t->soft[1], frame, 0, at, once, most);
    /* What is in the line keeps the limits in every frame, so a stage for which the bundle has nothing passes. */
    if (most[0] + t->n_rep_hard + x->n_rep_hard > t->cfg->max_hard || most[1] + t->n_rep_soft + x->n_rep_soft > t->cfg->max_soft)
        return KW_ENOSPC;
    for (i = 0; i < 2u; i++) {              /* both may go behind the same job: the first ones come last */
        if (x->h[i] == NULL)
            continue;
        for (j = x->h[i]; j != NULL; j = j->next) {
            WALK();
            j->due = frame;
            j->state = now ? state_run(j, groups_on(t)) : state_line(j);
            j->trig = t;
        }
        splice(first, last, x->h[i], x->tl[i], at[i]);
        if (!now && frame == t->seq + 1u)
            t->hint[i] = x->tl[i];
    }
    t->n_jobs = (uint8_t)(t->n_jobs + n);
    t->n_rep_hard = (uint8_t)(t->n_rep_hard + x->n_rep_hard);
    t->n_rep_soft = (uint8_t)(t->n_rep_soft + x->n_rep_soft);
    return KW_OK;
}

void kw_trig_txn_begin(kw_trig_txn_t *x, kw_trig_t *t)
{
    memset(x, 0, sizeof(*x));
    x->trig = t;
}

int kw_trig_txn_add(kw_trig_txn_t *x, kw_trig_job_t *j)
{
    uint32_t i = IS_FIRST(j);
    const kw_trig_job_t *q = x->h[i], *p = NULL;
    int r = check(x->trig, j);

    /* If another call has posted a job of the bundle, its links lead into a list of the trigger: neither go there nor write. */
    while (q != NULL && q != j && !listed(q)) {
        p = q;
        q = q->next;
    }
    if (r == KW_OK && (q != NULL || p != x->tl[i] || !links_free(x->trig, j)))
        r = KW_EBUSY;
    if (r == KW_OK && (uint32_t)x->n_hard + x->n_soft == 255u)
        r = KW_ENOSPC;
    if (r != KW_OK) {
        if (x->err == 0)
            x->err = (int8_t)r;
        return r;
    }
    kw_smp_mb();                            /* the links are read and written after links_free() has given them */
    put(&x->h[i], &x->tl[i], j, x->tl[i]);
    if (x->h[i] == j)
        j->prev = j;                        /* the mark of the first job; splice() writes over it */
    if (IS_SOFT(j)) {
        x->n_soft++;
        x->n_rep_soft = (uint8_t)(x->n_rep_soft + (j->period != 0u));
    } else {
        x->n_hard++;
        x->n_rep_hard = (uint8_t)(x->n_rep_hard + (j->period != 0u));
    }
    return KW_OK;
}

void kw_trig_txn_set(kw_trig_txn_t *x, const kw_trig_set_t *set)
{
    x->set = set;
    x->has_set = 1;
}

int kw_trig_txn_commit(kw_trig_txn_t *x, uint32_t frame, uint32_t *got)
{
    kw_trig_t *t = x->trig;
    uint32_t key, ahead;
    int r = x->err, now;

    if (r != KW_OK)
        return r;
    key = kw_spin_lock(&t->lock);
    ahead = frame - t->seq;
    now = ahead == 0u && (t->stage & STAGE_ISR) != 0u && x->n_soft != 0u && x->n_hard == 0u && x->has_set == 0u;
    if (!intact(t, x)) {
        r = KW_EBUSY;
    } else if (ahead > 0x7FFFFFFFu || (ahead == 0u && !now)) {
        STAT(t->stats.late_post++);
        r = KW_ELATE;
    } else if (ahead > KW_CFG_TRIG_HORIZON) {
        r = KW_EINVAL;
    } else if (x->has_set != 0u && ahead != 1u && ends_now(t)) {
        r = KW_EBUSY;
    } else {
        r = admit_all(t, x, frame, now);
        if (r == KW_OK && x->has_set != 0u)
            replace(t, x->set, frame);
    }
    kw_spin_unlock(&t->lock, key);
    if (r != KW_OK)
        return r;
    kw_trig_txn_begin(x, t);
    if (got != NULL)
        *got = frame;
    return KW_OK;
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
KW_EXPORT_RULE(trig, "nofollow kw_trig_ent kw_trig_job kw_trig_set kw_workq");
KW_EXPORT_ATTR(trig, kw_trig_init, kw_trig_init, "uses=kw_trig,kw_trig_cfg");
KW_EXPORT(trig, kw_trig_destroy);
KW_EXPORT(trig, kw_trig_find);
KW_EXPORT(trig, kw_trig_fire);
KW_EXPORT(trig, kw_trig_frame);
KW_EXPORT(trig, kw_trig_done);
KW_EXPORT(trig, kw_trig_wait);
KW_EXPORT_ATTR(trig, kw_trig_set_swap, kw_trig_set_swap, "uses=kw_trig_ent,kw_trig_ctx");
/* The layout of a job holds that of its entry; what a function of it is told is only behind a pointer. */
KW_EXPORT_ATTR(trig, kw_trig_job_init, kw_trig_job_init, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_post, kw_trig_post, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_post_in, kw_trig_post_in, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_cancel, kw_trig_cancel, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_job_wait, kw_trig_job_wait, "uses=kw_trig_ctx");
KW_EXPORT(trig, kw_trig_txn_begin);
KW_EXPORT_ATTR(trig, kw_trig_txn_add, kw_trig_txn_add, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_txn_set, kw_trig_txn_set, "uses=kw_trig_ent,kw_trig_ctx");
KW_EXPORT(trig, kw_trig_txn_commit);
