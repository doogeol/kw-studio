/* kw-rtos triggers: work that runs in step with a frame, such as the vertical sync of a display.
 *
 * A trigger counts frames. The interrupt handler of its source calls kw_trig_fire(); the frame number goes up by one, and
 * what is due in that frame runs in a fixed order:
 *
 *   1. ISR stage, inside kw_trig_fire():  jobs with KW_TRIG_F_FIRST, the first n_hard entries of the standing list, the
 *                                         other jobs. Modes ISR, NOTIFY, SEM and WORK
 *   2. soft stage, after the ISR stage:   the same with mode SOFT and the last n_soft entries of the list
 *   3. threads, by their priority
 *
 * The standing list (kw_trig_set_t) is constant data of the application and is replaced as a whole, between two frames. A
 * job (kw_trig_job_t) belongs to its caller and is posted for a frame number, once or repeated.
 *
 * Frames are not time: when the source stops or changes its rate, so do they. Frame numbers have 32 bits and pass zero after
 * about 207 days at 240 Hz: compare them by their difference, (int32_t)(a - b) < 0, never with a < b.
 *
 * No function may be called from an interrupt that is more urgent than KW_CFG_KERNEL_IRQ_PRIO (kw/kw_arch.h).
 * The names of the contexts (thread, interrupt, boot, any) are those of kw/kw.h. Component trig, KW_CFG_TRIG=1.
 *
 * The soft stage needs KW_CFG_TRIG_SOFT=1 and a spare interrupt line that no hardware uses: a devicetree node with
 * compatible "kw,trig-soft", the label trig_soft and an `interrupts` property. The line has to be less urgent than every line
 * whose handler calls kw_trig_fire(), and is best the least urgent of all. Then the stage runs behind every handler and before
 * every thread, with two costs: a tick waits for the end of the stage, which must therefore be shorter than a tick, and so does
 * a call from another core.
 *
 * What the application may rely on in every build with a soft stage: SOFT work runs on the core of kw_trig_fire() after the ISR
 * stage of its frame. If it has not started when the next frame does, it is dropped and reported, or with KW_TRIG_F_RUN_LATE it
 * runs one frame late. A frame may start in the middle of a function of the soft stage, which goes on afterwards. */
#ifndef KW_TRIG_H
#define KW_TRIG_H

#include <kw/kw.h>
#include <kw/kw_work.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kw_trig kw_trig_t;
typedef struct kw_trig_job kw_trig_job_t;
struct kw_trig_ctx;

/* What an entry does (kw_trig_ent_t.mode). */
enum {
    KW_TRIG_ISR,                /* calls fn in the ISR stage */
    KW_TRIG_SOFT,               /* calls fn in the soft stage. KW_CFG_TRIG_SOFT=0: not there */
    KW_TRIG_WORK,               /* kw_work_submit() to the queue of the trigger, in the ISR stage */
    KW_TRIG_NOTIFY,             /* kw_thread_notify(), in the ISR stage */
    KW_TRIG_SEM                 /* kw_sem_give(), in the ISR stage */
};

/* Flags of a job (kw_trig_ent_t.flags); an entry of a standing list has none. */
#define KW_TRIG_F_FIRST    0x01u        /* before the standing list; several of them in the order in which they were posted */
#define KW_TRIG_F_RUN_LATE 0x02u        /* SOFT: runs also when it is one frame late, with c->late == 1. Else it is dropped
                                         * and reported */
#define KW_TRIG_F_GROUP(n) ((n) << 4)   /* group 1..15 of the job: it runs only while bit n of `groups` of the standing list
                                         * is set. 0: always. While it is off a repeated job moves on by its period without a
                                         * run and without a report, and `count` stays; a job for one frame is gone. Frames that
                                         * are lost to a SOFT job (`missed`) follow the same rule */

/* One thing to do. In a standing list it may be const data in flash. The layout is part of the module ABI. */
typedef struct kw_trig_ent {
    void (*fn)(const struct kw_trig_ctx *c, void *arg);     /* ISR, SOFT: must not block. Other modes: not used */
    void *arg;                  /* ISR, SOFT: for fn. WORK: kw_work_t *, NOTIFY: kw_thread_t *, SEM: kw_sem_t * */
    uint32_t bits;              /* NOTIFY: the bits; bit 31 belongs to the drivers */
    uint8_t mode, flags;        /* KW_TRIG_ISR...; KW_TRIG_F_... */
    uint16_t rsv;               /* 0 */
} kw_trig_ent_t;

/* What a function of an entry is told. Lives on the stack of the stage: valid during the call. Part of the module ABI. */
typedef struct kw_trig_ctx {
    kw_trig_t *trig;
    uint32_t frame;             /* the frame that this belongs to */
    uint32_t late;              /* frames that had started since then when this was called: 0 is normal */
    uint32_t t0;                /* kw_arch_cycles_local() at the entry of the last kw_trig_fire(); 0 if the port has none */
    kw_trig_job_t *job;         /* NULL for an entry of the standing list */
    const kw_trig_ent_t *ent;   /* the entry; NULL if a report is about none */
} kw_trig_ctx_t;

/* A standing list: what runs in every frame while this list is the current one, in the order of the array. The kernel does
 * not check it: the first n_hard entries must have a mode of the ISR stage, the n_soft behind them the mode SOFT, and no
 * NOTIFY bit 31. Put the wake-ups behind the functions that write what the woken threads read. With KW_CFG_TRIG_SOFT=0
 * n_soft must be 0. Part of the module ABI. */
typedef struct kw_trig_set {
    const kw_trig_ent_t *ent;
    uint8_t n_hard, n_soft;
    uint16_t groups;            /* bit n: jobs of KW_TRIG_F_GROUP(n) run */
} kw_trig_set_t;

/* A job. The memory is the caller's, from kw_trig_post() until it is idle again. Only the kernel writes the fields after
 * kw_trig_job_init(). The layout does not depend on options: it is part of the module ABI. */
struct kw_trig_job {
    kw_trig_job_t *next, *prev;
    kw_trig_ent_t e;
    kw_trig_t *trig;
    uint32_t due;               /* frame in which it runs */
    uint16_t period, count;     /* period 0: once, k: every k frames; count: runs that are left, 0: until it is cancelled. It
                                 * is 1 in the last run and stays so */
    uint8_t state, rsv;
    uint16_t missed;            /* runs that did not take place: dropped, or their frame had started before the run in front of
                                 * them ended. They use up `count` like others: a repeated job never lags behind its period.
                                 * Frames in which the group of the job is off are no runs: they are not counted and take nothing
                                 * from `count`. For frames that are lost together, the list of the last frame that has started
                                 * says whether it is off */
};

/* Reasons of kw_trig_cfg_t.on_miss. */
enum {
    KW_TRIG_MISS_DROP = 1,      /* SOFT work was not started before the next frame and is dropped */
    KW_TRIG_MISS_LATE,          /* the same, but it has KW_TRIG_F_RUN_LATE, is one frame late and runs now */
    KW_TRIG_MISS_OVERRUN,       /* a frame started before the soft stage of the one before had ended: c->frame, no entry */
    KW_TRIG_MISS_SET,           /* the SOFT entries of the standing list are dropped for this frame, all of them: no entry */
    KW_TRIG_MISS_DEADLINE,      /* SOFT work was not started within soft_deadline, with c->late == 0. It is dropped, or runs now
                                 * if it has KW_TRIG_F_RUN_LATE */
    KW_TRIG_MISS_BUDGET,        /* the ISR stage took longer than isr_budget */
    KW_TRIG_MISS_WORK,          /* the work item was still waiting in its queue from before, or the trigger has no queue */
    KW_TRIG_MISS_WAKE,          /* the wake-up failed: the semaphore was at its maximum, or the entry names no thread. Bits that
                                 * the thread has not taken yet are no failure and are not reported, they stay set: the thread
                                 * compares kw_trig_frame(), or the entry uses a semaphore with a maximum of 1 */
    KW_TRIG_MISS_REFIRE         /* kw_trig_fire() came before the ISR stage had ended, and did nothing */
};

/* Flags of kw_trig_cfg_t.flags: what loadable modules must not do with this trigger (KW_EPERM). A job is taken for one of a
 * module if its function, or the job itself, lies in the block that the loader has made for the module, .bss included: not
 * the memory of kw_malloc(). Only looked at when the job is posted; standing lists are not. */
#define KW_TRIG_MOD_NO_ISR    0x01u     /* post jobs of mode ISR */
#define KW_TRIG_MOD_NO_ATTACH 0x02u     /* repeat without an end: period != 0 and count == 0 */

/* The constant part of a trigger. Must stay as long as the trigger: it keeps the pointer only. */
typedef struct kw_trig_cfg {
    const char *name;           /* for kw_trig_find(), different for each trigger. NULL: cannot be found */
    kw_workq_t *wq;             /* queue for the mode WORK. NULL: no such work */
    void (*on_miss)(const kw_trig_ctx_t *c, int reason);    /* reports KW_TRIG_MISS_..., in the stage in which it is noticed:
                                                             * interrupt context, no lock held, must not block. May be NULL */
    uint32_t isr_budget;        /* cycles of kw_arch_cycles_local() that the ISR stage may take. 0: not checked. Nor is it, or
                                 * the next one, on a port without a cycle counter */
    uint32_t soft_deadline;     /* cycles after kw_trig_fire() at which SOFT work must have started. 0: not checked */
    uint8_t max_hard, max_soft; /* jobs that may be due in one frame: for the ISR stage, for the soft stage */
    uint8_t max_jobs;           /* jobs that may be posted at a time, 1..255: a post walks past that many with interrupts
                                 * masked. 64 is a good value */
    uint8_t flags;              /* KW_TRIG_MOD_... */
} kw_trig_cfg_t;

/* Counters of a trigger, written with KW_CFG_TRIG_STATS=1. The numbers of 16 bits wrap. Cycles: 0 on a port without a
 * cycle counter; they include the interrupts that came in between. `fn_max` and `fn` are written together under the lock of the
 * trigger: who reads them without it may see the time of one function with the address of another. */
typedef struct kw_trig_stats {
    uint32_t isr_max;           /* longest ISR stage, cycles from the entry of kw_trig_fire() */
    uint32_t soft_end_max;      /* latest end of a turn of the soft stage, cycles from the entry of the last kw_trig_fire()
                                 * before the turn */
    uint32_t fn_max;            /* longest function, cycles */
    const void *fn;             /* that function */
    uint16_t overrun;           /* KW_TRIG_MISS_OVERRUN */
    uint16_t late_post;         /* calls that returned KW_ELATE */
    uint16_t dropped;           /* SOFT work that was dropped, each entry of a list */
    uint16_t refire;            /* KW_TRIG_MISS_REFIRE */
} kw_trig_stats_t;

/* A trigger. The layout is here only because a static variable needs a size, which no option changes. Read `stats`; the
 * other fields are the kernel's. */
struct kw_trig {
    kw_spinlock_t lock;
    uint32_t seq;                       /* last frame that has started */
    uint32_t done;                      /* last frame whose stages have ended */
    uint32_t t0;                        /* cycle counter at the entry of the last fire */
    const kw_trig_cfg_t *cfg;
    kw_trig_t *reg_next;                /* list of all triggers */
    kw_trig_t *soft_next;               /* triggers that wait for the soft stage */
    kw_trig_job_t *head, *tail;         /* posted jobs by frame */
    kw_trig_job_t *hint[2];             /* of the next frame: the last job without, the last with KW_TRIG_F_FIRST; NULL: not
                                         * known, or none */
    kw_trig_job_t *run[2], *soft[2];    /* first and last job taken out for the ISR stage and for the soft stage */
    kw_trig_job_t *busy[2];             /* the job whose turn it is in the ISR stage and in the soft stage; NULL: none.
                                         * KW_CFG_MODULES=1 only, and so is the NULL in soft_set[0] */
    const kw_trig_set_t *set;           /* the standing list; NULL: empty */
    const kw_trig_set_t *next_set;      /* replaces it from frame next_from on, if has_next */
    uint32_t next_from;
    struct {
        const kw_trig_set_t *set;
        uint32_t frame;
    } soft_set[2];                      /* lists with SOFT entries: the one in work, or NULL, with the frame of what the soft
                                         * stage does now; and the latest one, NULL when it is in work or done */
    uint8_t n_jobs;                     /* posted jobs */
    uint8_t n_rep_hard, n_rep_soft;     /* repeated ones among them */
    uint8_t stage;                      /* what runs now */
    uint8_t has_next;
    uint8_t closed;                     /* reserved, 0 */
    uint8_t rsv[2];
    kw_evt_t evt;                       /* threads that wait for the end of a frame or of a job: only its queue is used */
    kw_trig_stats_t stats;
};

/* ---- the trigger ------------------------------------------------------- */
/* Set up *t, whose content may be anything, and register it. The first frame will be number 1; until then
 * kw_trig_frame() and kw_trig_done() are 0. The standing list is empty.
 *   t     the trigger; its memory stays until kw_trig_destroy()
 *   cfg   its constant part
 * KW_OK; KW_EINVAL: a NULL, max_jobs is 0, *t is registered already, or the interrupt line of the soft stage cannot be
 * switched on, which the first call does (KW_CFG_TRIG_SOFT=1; its priority does not fit, see kw_arch_irq_enable()). Boot, but
 * with KW_CFG_TRIG_SOFT=1 only if KW_CFG_IRQ_CORE is 0; thread, with interrupts on. */
int kw_trig_init(kw_trig_t *t, const kw_trig_cfg_t *cfg);

/* Take *t out of the register. The caller has switched its source off first and waited for the handler
 * (kw_arch_irq_disable(), kw_arch_irq_sync()). No call that is given the trigger may be under way or come later, in any
 * context: one that has not taken a lock yet cannot be seen, and would use memory that is free. kw_trig_cancel() and
 * kw_trig_job_wait() are given a job only and may run at the same time.
 * KW_OK: the memory and the standing list are free; KW_EBUSY: a job is still posted, a stage has not ended, or a thread is
 * still in kw_trig_wait() or kw_trig_job_wait() on it, also one that was woken or has timed out and has not run since: nothing
 * has changed, call again later, which for a caller more urgent than that thread means after a sleep; KW_EINVAL: *t is not
 * registered. Thread. */
int kw_trig_destroy(kw_trig_t *t);

/* The registered trigger with this name, or NULL. The pointer is good until its owner destroys the trigger: find it again
 * after the module that owns it was unloaded. Thread. */
kw_trig_t *kw_trig_find(const char *name);

/* Start the next frame and run its ISR stage; returns when that has ended. This call is the deadline of the frame: what
 * asks for the frame later is too late (KW_ELATE).
 * To be called from one source only: a call before the ISR stage of the one before has ended starts no frame, it is
 * reported as KW_TRIG_MISS_REFIRE. Interrupt, on core KW_CFG_IRQ_CORE; or a thread inside kw_irq_lock(), which runs the
 * stage itself and must be bound to that core if the trigger has SOFT work. No lock may be held. */
void kw_trig_fire(kw_trig_t *t);

/* The soft stage. The handler of the line trig_soft, KW_DT_TRIG_SOFT_IRQ, calls it: kw_irq_dispatch() of the driver core
 * does. Only a firmware without the driver model (KW_CFG_DRIVER_MODEL=0), which has a kw_irq_dispatch() of its own, calls it
 * itself. Only with KW_CFG_TRIG_SOFT=1. Interrupt, on core KW_CFG_IRQ_CORE. */
void kw_trig_soft_run(void);

/* Number of the last frame that has started. One word is read, without a lock. Any context. */
uint32_t kw_trig_frame(const kw_trig_t *t);

/* Number of the last frame whose ISR stage and soft stage have both ended; so have those of all frames before it. What
 * they wrote is visible to the caller. One word is read, without a lock. Any context. */
uint32_t kw_trig_done(const kw_trig_t *t);

/* Wait until kw_trig_done() has reached `frame`.
 *   timeout   ticks, KW_NO_WAIT or KW_FOREVER
 * KW_OK: it has, now or before the call. Else KW_ETIMEOUT; KW_EAGAIN with KW_NO_WAIT; KW_EISR where blocking is not allowed,
 * functions of a stage included. Thread. */
int kw_trig_wait(kw_trig_t *t, uint32_t frame, uint32_t timeout);

/* Replace the standing list from the next frame on. No frame runs parts of two lists.
 *   set    the new list, which must stay with its entries until it is replaced and released. NULL: an empty list
 *   from   gets the first frame that uses the new list. May be NULL
 * 0: the old list is not in use any more, its memory is free now. 1: frame *from - 1 still runs with the old list, which is
 * free when kw_trig_done() has reached that frame. No later call changes that: until then kw_trig_txn_commit() refuses a list for
 * a frame after *from.
 * The new list is in force from the moment no frame runs: at once with 0, with 1 when frame *from - 1 has ended. From then on
 * only another list for frame *from takes its place; one that kw_trig_txn_commit() brings for a later frame comes behind it.
 * Only one replacement can wait, those of kw_trig_txn_commit() included: a second call before the first has taken place takes
 * it back. The list of the first was then never used and is free at once; the return value is about the list that the running
 * frame uses. Posted jobs stay as they are. Any context, functions of a stage included: they always get 1. */
int kw_trig_set_swap(kw_trig_t *t, const kw_trig_set_t *set, uint32_t *from);

/* ---- jobs -------------------------------------------------------------- */
/* Prepare a job. It must not be posted, and its function must not run: the kernel's fields are written, too. Memory that was
 * never prepared must not be given to the other functions.
 *   e        what it does; copied
 *   period   0: once; k: every k frames, at most KW_CFG_TRIG_HORIZON
 *   count    with a period: number of runs, 0: until it is cancelled. Else not used. After the last run it has to be prepared
 *            again to get another number: posted as it is, it runs once
 * Any context. */
void kw_trig_job_init(kw_trig_job_t *j, const kw_trig_ent_t *e, uint16_t period, uint16_t count);

/* Post a job for a frame. A job never runs in another frame than the one that the caller is told. Jobs of one frame run in the
 * order in which they came into the line; a repeated job comes into it again after each run.
 * While the function of a job runs, the job may be posted again, by itself or by others: that takes the place of its next
 * repetition, and the period goes on from the new frame. If this fails, the repetition stays as it was.
 * A frame has room for max_hard jobs of the ISR stage and max_soft of the soft stage. A repeated job takes one of them in every
 * frame, whatever its period.
 *   frame   absolute number, at most KW_CFG_TRIG_HORIZON after kw_trig_frame()
 *   got     gets the frame of the first run. May be NULL
 * A SOFT job may also be posted for the frame that has just started, as long as its ISR stage runs: an ISR function can say
 * what the soft stage of its own frame has to do.
 * KW_OK. Else nothing is posted: KW_ELATE: the frame has started already (SOFT: its ISR stage has ended); KW_ENOSPC: more
 * than max_hard, max_soft or max_jobs; KW_EINVAL: the frame or the period is beyond KW_CFG_TRIG_HORIZON, NOTIFY bit 31, an
 * unknown mode; KW_EBUSY: the job is posted already, or it was cancelled and its function has not returned yet; KW_EPERM:
 * the trigger refuses this to modules; KW_ENOTSUP: SOFT with KW_CFG_TRIG_SOFT=0, WORK for a trigger without a queue.
 * Interrupts are masked while the posted jobs are searched. A job for a frame behind those of all others is put there at once,
 * a repeated job looks at each of them, any other at max_jobs at the most. A job may not be posted to two triggers at the
 * same moment. Any context. */
int kw_trig_post(kw_trig_t *t, kw_trig_job_t *j, uint32_t frame, uint32_t *got);

/* The same for a frame counted from now.
 *   frames   1: the next frame, ... KW_CFG_TRIG_HORIZON
 * Results as for kw_trig_post(), but never KW_ELATE; KW_EINVAL also for frames == 0. Any context. */
int kw_trig_post_in(kw_trig_t *t, kw_trig_job_t *j, uint32_t frames, uint32_t *got);

/* Post a job from the next frame on: with period 1 and count 0 it runs in every frame until kw_trig_cancel(). Results as
 * for kw_trig_post_in(). Any context. */
static inline int kw_trig_attach(kw_trig_t *t, kw_trig_job_t *j, uint32_t *got) { return kw_trig_post_in(t, j, 1u, got); }

/* Results of kw_trig_cancel(). */
enum {
    KW_TRIG_REMOVED = 0,        /* taken out before it ran; *from is the frame in which it would have run */
    KW_TRIG_RUNNING = 1,        /* it runs now, for the last time; *from is the frame after that. Its memory is free after
                                 * kw_trig_job_wait() */
    KW_TRIG_IDLE = 2            /* it was not posted; *from is not written */
};

/* Take back a job, repeated or not. The job must have been prepared with kw_trig_job_init(). While its function runs it cannot be
 * posted again after this (KW_EBUSY), not even by the function.
 *   from   gets the first frame in which the job does not run any more. May be NULL
 * KW_TRIG_REMOVED, KW_TRIG_RUNNING, KW_TRIG_IDLE. Any context. */
int kw_trig_cancel(kw_trig_job_t *j, uint32_t *from);

/* Wait until the function of the job has returned, if it runs now. It does not wait for a job that is only posted.
 *   timeout   ticks, KW_NO_WAIT or KW_FOREVER
 * KW_OK: this run is over, or none was at work. A repeated job goes on: kw_trig_cancel() comes first when the memory is to be
 * free. Else KW_ETIMEOUT, KW_EAGAIN, KW_EISR as for kw_trig_wait(). Thread. */
int kw_trig_job_wait(kw_trig_job_t *j, uint32_t timeout);

/* ---- several jobs in one frame ----------------------------------------- */
/* A bundle: jobs, and a standing list, that start in the same frame or not at all. On the stack of the caller, who alone uses
 * it; the fields are the kernel's. A bundle that is not wanted any more is just left: until kw_trig_txn_commit() the trigger
 * knows nothing of it. Part of the module ABI. */
typedef struct kw_trig_txn {
    kw_trig_t *trig;
    kw_trig_job_t *h[2], *tl[2];        /* first and last job: without, with KW_TRIG_F_FIRST */
    const kw_trig_set_t *set;           /* counts if has_set */
    uint8_t n_hard, n_soft;             /* jobs of the ISR stage, of the soft stage */
    uint8_t n_rep_hard, n_rep_soft;     /* repeated ones among them */
    uint8_t has_set;
    int8_t err;                         /* why the first kw_trig_txn_add() that failed did so */
    uint8_t rsv[2];
} kw_trig_txn_t;

/* Make *x, whose content may be anything, an empty bundle for the trigger. Any context. */
void kw_trig_txn_begin(kw_trig_txn_t *x, kw_trig_t *t);

/* Add a job. It must have been prepared with kw_trig_job_init(), and as long as the bundle is to be committed no other call may
 * post or prepare it, or add it to another bundle: the bundle uses its memory. In their frame the jobs of a bundle run in the
 * order in which they were added, those with KW_TRIG_F_FIRST first. No lock is taken; the call looks at each job that was added
 * before.
 * KW_OK. Else the job is not in the bundle, and kw_trig_txn_commit() will refuse the bundle with the same result, so that only
 * its result has to be looked at: KW_EBUSY: the job is posted, or in this bundle, already, or another call has posted a job of
 * this bundle since it was added: the bundle has to be made anew. While its function runs a job for one frame may be added, by
 * the function or by others, but not a repeated one that has runs left (kw_trig_post() takes that); KW_ENOSPC: more than 255
 * jobs; KW_EINVAL, KW_EPERM, KW_ENOTSUP as for kw_trig_post().
 * A job of the bundle that another call has posted against the rule is found here or by kw_trig_txn_commit(), except while that
 * call runs at the same moment as this one: that can damage the line of the trigger. Any context. */
int kw_trig_txn_add(kw_trig_txn_t *x, kw_trig_job_t *j);

/* Let the bundle replace the standing list as well, from its frame on: the groups of its jobs are already those of the new list.
 *   set   as for kw_trig_set_swap(). A second call takes the place of the first
 * Any context. */
void kw_trig_txn_set(kw_trig_txn_t *x, const kw_trig_set_t *set);

/* Post the bundle for a frame: all of it or, with any result but KW_OK, nothing.
 *   frame   absolute number, at most KW_CFG_TRIG_HORIZON after kw_trig_frame()
 *   got     gets the frame. May be NULL
 * KW_OK: every job is posted as if by kw_trig_post(), and the bundle is empty again. That one of the jobs is dropped later does
 * not take the others back. Else the bundle stays as it was, and can be committed for another frame: the result of
 * kw_trig_txn_add() that failed; KW_ELATE, KW_EINVAL, KW_ENOSPC as for kw_trig_post(), about all jobs together; KW_EBUSY: a job
 * was cancelled while its function runs, which has not returned yet, or has been posted by another call since it was added:
 * after that the bundle has to be made anew; or a frame runs, another list replaces the one of this frame in the next, and this
 * bundle has a list for a later frame: it can be committed as it is when the running frame has ended. The frame whose ISR stage
 * runs is open for a bundle that has only SOFT jobs and no list.
 * With a list: it replaces the standing list in that frame, also if that is far ahead. The old one is free when kw_trig_done() has
 * reached the frame before it, if no other list is committed until then.
 * Only one replacement can wait. One for the next frame is in force as soon as no frame runs (kw_trig_done() ==
 * kw_trig_frame()), although its frame has not started: a list for a later frame does not take it back but comes behind it. It
 * runs in its frames and is free when kw_trig_done() has reached the frame before that of this bundle. Only a list for the same
 * frame takes its place; then it was never used and is free at once. Any other replacement that still waits is taken back by
 * this one: its list was never used and is free at once, and the list that it was to replace stays in use until the frame of
 * this bundle. Who cannot tell the two cases apart waits for the later moment: after KW_OK every list that was given before is
 * free when kw_trig_done() has reached the frame before that of this bundle, if no other list is committed until then. Lists for
 * frames behind the next one should all come from one owner, who knows which one was the last.
 * Interrupts are masked while the posted jobs, max_jobs at the most, are searched and those of the bundle are put in line. For a
 * frame behind those of all posted jobs only the latter counts. Any context. */
int kw_trig_txn_commit(kw_trig_txn_t *x, uint32_t frame, uint32_t *got);

#if KW_CFG_MODULES
/* ---- unload of a module ------------------------------------------------ */
/* For the module loader: take out of all triggers what lies in [lo, hi).
 *   - A job whose object, function or argument lies there is taken back like by kw_trig_cancel(). So a job of the firmware
 *     that wakes a thread of the module goes, too.
 *   - A standing list that lies there, or whose entries do, gives way to an empty list; one that still waits for its frame does
 *     so in that frame. The functions and arguments of the entries of another list are not looked at.
 *   - A trigger that lies there, or whose kw_trig_cfg_t does, is taken out of the register, and all jobs that were posted to it,
 *     the firmware's as well, are idle afterwards: kw_trig_cancel() returns KW_TRIG_IDLE for them. Its owner has switched its
 *     source off before. Threads of others in kw_trig_wait() on it are left waiting; kw_thread_scan_range() counts them.
 * Returns the number of jobs taken back; or -1 while one of these jobs or lists runs, or a stage of such a trigger has not ended:
 * call again, a running job is not repeated any more. Interrupts are masked while the jobs of one trigger are searched. Thread
 * context, does not block. */
int kw_trig_purge_range(uintptr_t lo, uintptr_t hi);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_TRIG_H */
