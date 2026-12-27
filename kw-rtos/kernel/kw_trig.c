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
 * wait for it in the order of their fires. One turn of a trigger covers the frames that had started when the turn began.
 * kw-rtos 트리거다(kw/kw_trig.h). 트리거마다 잠금 하나로 프레임에 어떤 작업이 속하는지 결정한다. 이 잠금을 잡고 목록이나
 * 작업의 함수를 호출하지 않는다. 전체 트리거 목록에는 별도 잠금이 있으며 두 잠금을 동시에 잡지 않는다. 트리거를 목록에서
 * 제거할 때는 반드시 커널 잠금을 잡아야 하므로 커널 잠금이 있으면 목록 잠금을 푼 뒤에도 목록의 트리거를 살펴볼 수 있다. 등록한
 * 작업은 한 줄로 정렬한다. 프레임순으로 놓고 같은 프레임에서는 KW_TRIG_F_FIRST가 있는 작업을 앞세우고 그 안에서는 등록 순서를
 * 따른다. 대기열의 모든 작업은 실행 중인 프레임보다 뒤에 실행된다. 잠금을 잡고 순회하므로 각 작업을 최대 한 번 방문하고 총
 * max_jobs개를 넘지 않는다. kw_trig_fire()는 해당 프레임의 작업을 꺼낸다. ISR 단계 작업은 반환 시 다시 비는 `run` 목록으로,
 * 소프트 단계 작업은 `soft` 목록 끝으로 순서대로 보낸다. 소프트 단계는 kw_trig_fire()를 실행한 코어에서 소프트웨어로 요청하는
 * 더 낮은 우선순위의 인터럽트 라인(KW_CFG_TRIG_SOFT)을 쓴다. 도중에 프레임이 시작돼도 다음 작업이 프레임 번호로 알아차린다.
 * 트리거는 발생 순서대로 소프트 단계를 기다린다. 한 트리거의 한 차례에는 그 차례가 시작될 때까지 시작한 프레임을 처리한다. */
#include <string.h>
#include "kw_internal.h"
#include <kw/kw_trig.h>
#include <kw/kw_export.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>               /* kw_mod_base() / kw_mod_base() 사용 */
#endif
#if KW_CFG_TRIG_SOFT
#include "devicetree_facts.h"           /* the line of the soft stage / 소프트 단계의 인터럽트 라인 */
#endif

/* Modules are compiled against these, and no option may change them. The host has pointers of another size.
 * 모듈은 이 값에 맞춰 컴파일하므로 어떤 옵션도 값을 바꾸면 안 된다. 호스트는 포인터 크기가 다르다. */
#define SIZE_IS(type, bytes) _Static_assert(sizeof(void *) != 4u || sizeof(type) == (bytes), "size of " #type)
SIZE_IS(kw_trig_ent_t, 16u);
SIZE_IS(kw_trig_ctx_t, 24u);
SIZE_IS(kw_trig_set_t, 8u);
SIZE_IS(kw_trig_job_t, 40u);
SIZE_IS(kw_trig_txn_t, 32u);
SIZE_IS(kw_trig_cfg_t, 24u);
SIZE_IS(kw_trig_stats_t, 24u);
SIZE_IS(kw_trig_t, 156u);

/* kw_trig_t.stage. While one of them is set kw_trig_t.done is behind seq, so kw_trig_destroy() refuses.
 * kw_trig_t.stage의 비트다. 하나라도 설정돼 있으면 kw_trig_t.done이 seq보다 뒤처져 kw_trig_destroy()가 거부한다. */
#define STAGE_ISR  0x01u        /* kw_trig_fire() is at work / kw_trig_fire() 실행 중 */
#define STAGE_WAIT 0x02u        /* a turn of the soft stage is asked for / 소프트 단계의 실행 차례를 요청함 */
#define STAGE_SOFT 0x04u        /* a turn of the soft stage is at work / 소프트 단계 실행 중 */

/* kw_trig_job_t.state. A job that is idle has none of these, and its field trig is NULL.
 * kw_trig_job_t.state의 비트다. 유휴 작업에는 이 비트가 하나도 없으며 trig 필드는 NULL이다. */
#define JOB_LINE 0x01u          /* in the line / 대기열에 있음 */
#define JOB_RUN  0x02u          /* taken out of it for a frame that has started; its turn has not come
                                 * 시작한 프레임을 위해 대기열에서 꺼냈으나 아직 차례가 오지 않음 */
#define JOB_BUSY 0x04u          /* its turn: what it does is being done, without the lock. With LINE or RUN: posted again
                                 * 차례가 와서 잠금 없이 실행 중이다. LINE 또는 RUN도 있으면 다시 등록된 상태다. */
#define JOB_SEAT 0x08u          /* with BUSY: goes back into the line by itself, and is still counted for that
                                 * BUSY와 함께 설정되면 스스로 대기열에 복귀하며 그 몫까지 계속 집계한다 */
#define JOB_OFF  0x10u          /* with BUSY: cancelled / BUSY와 함께 설정되면 취소된 작업 */
#define JOB_MUTE 0x20u          /* with RUN: its group is not in the list of the frame
                                 * RUN과 함께 설정되면 해당 프레임의 목록에 이 그룹이 없음 */
#define JOB_WAIT 0x40u          /* with BUSY: a thread waits for its end, or did
                                 * BUSY와 함께 설정되면 종료를 기다리는 스레드가 있거나 있었음 */

#if KW_CFG_TRIG_STATS
#define STAT(x) ((void)(x))
#else
#define STAT(x) ((void)0)
#endif

/* A test counts the jobs that are visited with the lock held.
 * 테스트에서 잠금을 잡은 동안 방문한 작업 수를 센다. */
#ifdef KW_TRIG_COUNT_WALK
extern uint32_t kw_trig_walked;
#define WALK() ((void)kw_trig_walked++)
#else
#define WALK() ((void)0)
#endif

/* A test holds a thread between its first look at a job and the lock of the trigger. 0: no lock is held yet; 1: the owner was
 * read and is held (OWNER_HOLD()), and is used next.
 * 테스트에서 스레드가 작업을 처음 확인한 뒤 트리거를 잠그기 전에 멈춰 둔다. 0이면 아직 아무 잠금도 잡지 않았다. 1이면 소유자를
 * 읽고 보호한 상태(OWNER_HOLD())로 다음에 이 소유자를 사용한다. */
#ifdef KW_TRIG_SEAM_OWNER
extern void kw_trig_seam_owner(int place);
#else
#define kw_trig_seam_owner(place) ((void)0)
#endif

/* A test takes the links of a job at the first moment at which another core may. The lock of the trigger is held.
 * 테스트에서 다른 코어가 작업 링크를 가져갈 수 있는 첫 순간에 링크를 가져간다. 트리거 잠금을 잡은 상태다. */
#ifdef KW_TRIG_SEAM_FREE
extern void kw_trig_seam_free(kw_trig_job_t *j);
#else
#define kw_trig_seam_free(j) ((void)0)
#endif

#if KW_CFG_TRIG_SOFT
#define IS_SOFT(j) ((j)->e.mode == KW_TRIG_SOFT)
#else
#define IS_SOFT(j) 0            /* never posted / 등록된 적 없음 */
#endif
/* Only the unload of a module asks what is at work.
 * 모듈을 언로드할 때만 실행 중인 작업을 확인한다. */
#if KW_CFG_MODULES
#define AT_WORK(x) ((void)(x))
#else
#define AT_WORK(x) ((void)0)
#endif
#define IS_FIRST(j) (((j)->e.flags & KW_TRIG_F_FIRST) != 0u)

static kw_spinlock_t reg_lock;          /* for the list of all triggers and for the one of the soft stage
                                         * 전체 트리거 목록과 소프트 단계 목록에 사용한다 */
static kw_trig_t *reg_first;
#if KW_CFG_TRIG_SOFT
static kw_trig_t *soft_first, *soft_last;       /* triggers with STAGE_WAIT; soft_last counts only while there is a first
                                                 * STAGE_WAIT가 설정된 트리거다. 첫 항목이 있을 때만 soft_last가 유효하다. */
static uint8_t soft_on;                 /* the line is on / 인터럽트 라인이 켜져 있음 */
#endif

/* The link that points to t, or the empty one at the end. reg_lock held.
 * t를 가리키는 링크 또는 끝의 빈 링크다. reg_lock을 잡은 상태다. */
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
    if (soft_on == 0u) {                    /* two callers at a time switch it on twice, which does no harm
                                             * 두 호출자가 동시에 켜면 두 번 켜지지만 문제없다 */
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

/* Kernel lock held.
 * 커널 잠금을 잡은 상태다. */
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
 * evt.nwait, which changes only inside that lock, counts a thread until its last access to *t.
 * 전체를 처리하는 동안 커널 잠금을 한 번 잡고 유지한다. 확인부터 종료까지 다른 쪽에서 트리거를 목록에서 뺄 수 없다. 이 잠금
 * 안에서만 바뀌는 evt.nwait에는 스레드가 *t에 마지막으로 접근할 때까지 포함된다. */
int kw_trig_destroy(kw_trig_t *t)
{
    kw_key_t k = kw_lock();
    int r;

    kw_raw_lock(&reg_lock);
    r = t != NULL && *reg_find(t) != NULL ? KW_OK : KW_EINVAL;
    kw_raw_unlock(&reg_lock);
    if (r == KW_OK) {                       /* before that nothing looks into *t / 그전에는 *t의 내용을 확인하지 않는다 */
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
    /* The names are compared with the lock held: one may lie in a module that is being unloaded.
     * 이름이 언로드 중인 모듈 안에 있을 수 있어 잠금을 잡고 비교한다. */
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

    kw_smp_mb();                            /* the caller may now reuse what the stages read
                                             * 이제 호출자가 각 단계에서 읽던 메모리를 재사용할 수 있다 */
    return n;
}

static void miss(const kw_trig_t *t, const kw_trig_ctx_t *c, int reason)
{
    if (t->cfg->on_miss != NULL)
        t->cfg->on_miss(c, reason);
}

/* ---- threads that wait --------------------------------------------------
 * 대기 중인 스레드 */
/* They are on the queue of t->evt and counted in its nwait, by the rules of kw_internal.h for an object with the lock t->lock.
 * wait_opt says for what a thread waits, wait_bits which one: the end of a frame, or that of a run of a job.
 * t->lock을 잠금으로 쓰는 객체에 대한 kw_internal.h 규칙에 따라 t->evt의 큐에 들어가며 nwait에 집계된다. wait_opt는 프레임
 * 종료와 작업의 한 차례 실행 종료 중 무엇을 기다리는지, wait_bits는 그 대상을 나타낸다. */
#define FOR_FRAME 0u
#define FOR_JOB   1u
_Static_assert(FOR_FRAME != KW_WAIT_WRITER && FOR_JOB != KW_WAIT_WRITER, "wait_opt of a trigger looks like that of a lock");
#define JOB_TAG(j) ((uint32_t)(uintptr_t)(j))

/* Wake who waits for the run of j that has ended, or with NULL for a frame up to t->done. Kernel lock and t->lock held.
 * 실행이 끝난 j를 기다리는 스레드를 깨운다. NULL이면 t->done까지의 프레임을 기다리는 스레드를 깨운다. 커널 잠금과 t->lock을
 * 잡은 상태다. */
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

/* Leaves the slow path: at once if `met`, else when woken.
 * `met`이면 즉시, 아니면 깨어날 때 느린 경로를 빠져나간다. */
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
 * comes after the last access.
 * t의 `stage`가 끝났다. 소프트 작업이 남아 있지 않으면 시작한 모든 프레임도 끝났다. 남아 있다면 소프트 단계가 한 차례 끝났을
 * 때만 `turn`까지의 프레임이 끝났다고 볼 수 있다. 플래그를 내리는 잠금 구간에서 프레임 번호도 기록한다. 그때까지는 누구도
 * 트리거를 없애지 않는다. 대기 스레드가 있으면 이 구간 전체에서 커널 잠금도 잡으므로 번호를 확인한 스레드는 마지막 접근이 끝난
 * 뒤에만 트리거를 없앨 수 있다. */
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
        kw_smp_mb();                        /* kw_trig_done() takes no lock / kw_trig_done()은 잠금을 잡지 않는다 */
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

/* ---- entries -----------------------------------------------------------
 * 항목 */
/* The function of c->ent. No lock held.
 * c->ent의 함수를 실행한다. 잡은 잠금은 없다. */
static void call(kw_trig_t *t, const kw_trig_ctx_t *c)
{
#if KW_CFG_TRIG_STATS
    void (*fn)(const kw_trig_ctx_t *, void *) = c->ent->fn;
    uint32_t key, n = kw_arch_cycles_local();

    fn(c, c->ent->arg);
    n = kw_arch_cycles_local() - n;
    if (n > t->stats.fn_max) {
        key = kw_spin_lock(&t->lock);       /* a frame may start here and have a longer one
                                             * 여기서 새 프레임이 시작돼 더 오래 걸리는 함수를 실행할 수 있다 */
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

/* One entry of the ISR stage, c->ent. No lock held.
 * ISR 단계의 항목 c->ent 하나를 처리한다. 잡은 잠금은 없다. */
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

/* ---- jobs --------------------------------------------------------------
 * 작업 */
/* The trigger of a job tells which lock guards the job, so it is read without one: a single word.
 * 작업을 보호하는 잠금은 해당 트리거가 정하므로 트리거는 잠금 없이 한 워드로 읽는다. */
static kw_trig_t *owner(const kw_trig_job_t *j)
{
    return *(kw_trig_t *const volatile *)&j->trig;
}

/* The links of j are the caller's as soon as another core sees this state (links_free()): what the kernel reads and writes of
 * them comes before.
 * 다른 코어가 이 상태를 보는 즉시 j의 링크는 호출자 소유가 된다(links_free()). 커널의 링크 읽기와 쓰기는 그보다 먼저 끝나야
 * 한다. */
static void set_free(kw_trig_job_t *j, uint8_t state)
{
    kw_smp_mb();
    *(volatile uint8_t *)&j->state = state;
    kw_trig_seam_free(j);
}

/* The last access to a job: its memory is the caller's from then on. Its links may be so already, when it was put into a bundle
 * while its function ran, and are left alone.
 * 작업에 대한 마지막 접근이다. 이후 메모리는 호출자 소유가 된다. 함수 실행 중 작업을 묶음에 넣었다면 링크는 이미 호출자 소유일
 * 수 있으므로 건드리지 않는다. */
static void idle(kw_trig_job_t *j)
{
    set_free(j, 0);
    kw_smp_mb();
    *(kw_trig_t *volatile *)&j->trig = NULL;
}

/* Count a job (n = 1) or take it out of the count (n = -1). A repeated one counts in every frame, whatever its period: so a
 * frame never gets more jobs than it may have when one goes back into the line, which cannot fail.
 * 작업 하나를 집계하거나(n = 1) 집계에서 뺀다(n = -1). 반복 작업은 주기와 관계없이 매 프레임에 집계한다. 그래야 실패할 수 없는
 * 대기열 복귀 때도 어느 프레임도 작업 수 한도를 넘지 않는다. */
static void book(kw_trig_t *t, const kw_trig_job_t *j, int n)
{
    uint8_t *rep = IS_SOFT(j) ? &t->n_rep_soft : &t->n_rep_hard;

    t->n_jobs = (uint8_t)(t->n_jobs + n);
    if (j->period != 0u)
        *rep = (uint8_t)(*rep + n);
}

/* p, which is in the line, stands before j.
 * 대기열의 p가 j보다 앞선다. */
static int in_front(const kw_trig_job_t *p, const kw_trig_job_t *j)
{
    int32_t d = (int32_t)(p->due - j->due);

    return d < 0 || (d == 0 && (IS_FIRST(p) || !IS_FIRST(j)));
}

/* The place of j in the line: behind the job that is returned, or at the front for NULL.
 *   most   NULL for a job that is counted already. Else gets how many jobs that run once, for the stage of j, one frame has:
 *          the frame of j, or for a repeated j the fullest frame of all, which takes a walk along the whole line
 * 대기열에서 j를 넣을 위치를 찾는다. 반환한 작업 뒤에 넣고 NULL이면 맨 앞에 넣는다. 이미 집계된 작업이면 most는 NULL이다. 그
 * 외에는 j와 같은 단계에 한 프레임이 가진 일회성 작업 수를 most로 받는다. j의 프레임을 기준으로 하되 j가 반복 작업이면 전체
 * 대기열을 순회해 가장 많이 찬 프레임을 기준으로 한다. */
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
                    p = t->hint[1];                 /* the others of the frame stand behind the first ones
                                                     * 프레임의 나머지 작업은 우선 작업들 뒤에 놓인다 */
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

/* Put a chain of jobs, from a to z, behind p into the list with these ends; NULL: to the front.
 * a부터 z까지 연결된 작업을 양 끝이 지정된 목록의 p 뒤에 넣는다. p가 NULL이면 맨 앞에 넣는다. */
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

/* The place of j in the list `soft`, as place() says it. j is for the frame whose ISR stage runs, the last one in there.
 * place()와 같은 방식으로 `soft` 목록에서 j의 위치를 찾는다. j는 ISR 단계가 실행 중인 프레임의 작업이며 해당 프레임은 이
 * 목록의 마지막이다. */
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

/* Bit n: jobs of group n run in the frame that has started last.
 * 비트 n이 설정되면 마지막으로 시작한 프레임에서 그룹 n의 작업을 실행한다. */
static uint32_t groups_on(const kw_trig_t *t)
{
    return 1u | (t->set != NULL ? t->set->groups : 0u);
}

static int group_on(const kw_trig_job_t *j, uint32_t groups)
{
    return (groups >> (j->e.flags >> 4) & 1u) != 0u;
}

/* The new state of a job that is put into the line, or that waits for its turn. What it does at this moment, and who waits for
 * that, stays.
 * 대기열에 들어가거나 차례를 기다리는 작업의 새 상태다. 지금 실행 중인 동작과 그 대기자는 그대로 둔다. */
static uint8_t state_line(const kw_trig_job_t *j)
{
    return (uint8_t)((j->state & (JOB_BUSY | JOB_WAIT)) | JOB_LINE);
}

static uint8_t state_run(const kw_trig_job_t *j, uint32_t groups)
{
    return (uint8_t)((j->state & (JOB_BUSY | JOB_WAIT)) | JOB_RUN | (group_on(j, groups) ? 0u : JOB_MUTE));
}

/* Take j out of the list with these ends. A job that is in no list leads to no other one, whose memory may be gone: intact().
 * 양 끝이 지정된 목록에서 j를 뺀다. 어떤 목록에도 없는 작업은 다른 작업을 가리키지 않는다. 다른 작업의 메모리는 이미 사라졌을
 * 수 있다(intact() 참고). */
static void take(kw_trig_job_t **first, kw_trig_job_t **last, kw_trig_job_t *j)
{
    *(j->prev != NULL ? &j->prev->next : first) = j->next;
    *(j->next != NULL ? &j->next->prev : last) = j->prev;
    j->next = NULL;
}

/* The same for one that waits for its turn.
 * 차례를 기다리는 작업에도 같은 처리를 한다. */
static void take_out(kw_trig_t *t, kw_trig_job_t *j)
{
    kw_trig_job_t **q = IS_SOFT(j) ? t->soft : t->run;

    take(&q[0], &q[1], j);
}

/* Everything that can be said about a job without the lock.
 * 잠금 없이 확인할 수 있는 작업 정보 전부다. */
static int check(const kw_trig_t *t, const kw_trig_job_t *j)
{
    uint32_t period = j->period;            /* a comparison of 16 bits with a horizon of 65535 is an error for the compiler
                                             * 16비트 값과 상한 65535를 비교하면 컴파일러 오류가 난다 */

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
 * Lock held.
 * 작업의 프레임 j->due에 맞춰 대기열에 넣는다. 해당 프레임의 ISR 단계가 실행 중이면 소프트 단계 목록에 넣는다. 잠금을 잡은
 * 상태다. */
static int admit(kw_trig_t *t, kw_trig_job_t *j)
{
    int now = IS_SOFT(j) && j->due == t->seq, seat = (j->state & JOB_SEAT) != 0u;
    kw_trig_job_t *p = NULL;
    uint32_t most = 0, n;

    if (seat)                               /* a repeated job that is posted again gives its own place back first
                                             * 다시 등록하는 반복 작업은 먼저 자기 자리를 돌려준다 */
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

/* `frame` is a number, or with `from_now` a distance from the last frame that has started.
 * `frame`은 프레임 번호다. `from_now`이면 마지막으로 시작한 프레임으로부터의 거리다. */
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
            j->due = due;                   /* it may run now, and go on from there / 지금 실행할 수 있으며 여기서부터 계속된다 */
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

/* Take back a job that is not idle, and store in *from the first frame without it. Lock held.
 * 유휴 상태가 아닌 작업을 취소하고 해당 작업이 없는 첫 프레임을 *from에 저장한다. 잠금을 잡은 상태다. */
static int withdraw(kw_trig_t *t, kw_trig_job_t *j, uint32_t *from)
{
    if ((j->state & JOB_LINE) != 0u) {
        kw_trig_job_t **hint = &t->hint[IS_FIRST(j)];           /* the other one is about jobs of the other kind
                                                                 * 다른 하나는 다른 종류의 작업에 관한 것이다 */

        if (*hint == j)
            *hint = j->prev != NULL && j->prev->due == j->due && IS_FIRST(j->prev) == IS_FIRST(j) ? j->prev : NULL;
        take(&t->head, &t->tail, j);
    } else if ((j->state & JOB_RUN) != 0u) {
        take_out(t, j);
    }
    if ((j->state & (JOB_LINE | JOB_RUN | JOB_SEAT)) != 0u)
        book(t, j, -1);
    if ((j->state & JOB_BUSY) != 0u) {      /* also if it has been posted again in the meantime
                                             * 그사이에 다시 등록됐어도 마찬가지다 */
        *from = (IS_SOFT(j) ? t->soft_set[0].frame : t->seq) + 1u;      /* no frame starts while the ISR stage runs
             * ISR 단계가 실행되는 동안에는 프레임이 시작되지 않는다 */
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
 * masked interrupts do the same.
 * 작업만 인자로 받는 호출이 트리거를 살펴보는 동안 그 트리거가 사라질 수 있다. kw_trig_destroy()는 작업이 끝나면 트리거를
 * 해제하고 kw_trig_purge_range()는 모듈 메모리가 사라지기 전에 작업을 유휴 상태로 만든다. 둘 다 커널 잠금 안에서 처리한다.
 * 따라서 소유자를 읽은 시점부터 소유자의 잠금을 포함해 마지막으로 접근할 때까지 커널 잠금을 유지한다. 단일 코어에서는
 * 인터럽트를 막아도 같다. */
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
            kw_smp_mb();                    /* the caller may now reuse the job / 이제 호출자가 작업을 재사용할 수 있다 */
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
            kw_raw_unlock(&t->lock);        /* it has run and may be with another trigger by now
                                             * 실행이 끝나 지금은 다른 트리거에 속해 있을 수 있다 */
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
            kw_smp_mb();                    /* the caller may now reuse the job / 이제 호출자가 작업을 재사용할 수 있다 */
            return KW_OK;
        }
        kw_trig_seam_owner(0);
        key = kw_lock();                    /* before the owner is read, as in kw_trig_cancel()
                                             * kw_trig_cancel()처럼 소유자를 읽기 전에 처리한다 */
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

/* The turn of j has come. If its group is off it only moves on. Lock held.
 * j의 차례다. 그룹이 꺼져 있으면 다음으로 넘어가기만 한다. 잠금을 잡은 상태다. */
static void begin(kw_trig_t *t, kw_trig_job_t *j)
{
    int on = (j->state & JOB_MUTE) == 0u;

    take_out(t, j);
    AT_WORK(t->busy[IS_SOFT(j)] = j);
    if (j->period != 0u && (!on || j->count != 1u)) {
        if (on && j->count != 0u)
            j->count--;
        j->state = JOB_BUSY | JOB_SEAT;
    } else {                                /* the last run. The count stays 1: 0 would mean without an end
                                             * 마지막 실행이다. 0은 무한 반복을 뜻하므로 횟수는 1로 남긴다. */
        book(t, j, -1);
        set_free(j, JOB_BUSY);
    }
}

/* The next frame of a repeated job. The frames that have started meanwhile are lost, and count as runs: a job never lags
 * behind its period. If its group is off they are no runs. Which list each of them had is not kept: the last one, which is
 * t->set as long as a stage runs, stands for all. 0: there is no run left.
 * 반복 작업의 다음 프레임을 구한다. 그사이 시작된 프레임은 놓친 것으로 보고 실행 횟수에 포함해 작업이 주기보다 뒤처지지 않게
 * 한다. 그룹이 꺼져 있으면 실행으로 세지 않는다. 프레임별 목록은 보관하지 않으므로 마지막 목록으로 모두 판단한다. 단계가 진행
 * 중인 동안에는 t->set이 마지막 목록이다. 0이면 남은 실행이 없다. */
static int move_on(const kw_trig_t *t, kw_trig_job_t *j)
{
    uint32_t n, late;

    j->due += j->period;
    late = t->seq - j->due;
    if (!IS_SOFT(j) || late > 0x7FFFFFFFu)
        return 1;                           /* always for the ISR stage: no frame starts while that runs
                                             * ISR 단계가 실행 중이면 새 프레임이 시작되지 않으므로 항상 성립한다 */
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

/* What j does is done. Lock held.
 * j의 동작이 끝났다. 잠금을 잡은 상태다. */
static void end(kw_trig_t *t, kw_trig_job_t *j)
{
    AT_WORK(t->busy[IS_SOFT(j)] = NULL);
    if ((j->state & JOB_SEAT) != 0u && move_on(t, j)) {
        j->state = JOB_LINE;
        put_in_line(t, j, place(t, j, NULL));
    } else if ((j->state & (JOB_LINE | JOB_RUN)) != 0u) {   /* it was posted again / 다시 등록된 작업이다 */
        j->state &= (uint8_t)~(JOB_BUSY | JOB_WAIT);
    } else {
        if ((j->state & JOB_SEAT) != 0u)
            book(t, j, -1);
        idle(j);
    }
}

/* The same without the lock, which is held on return.
 * 같은 처리를 잠금 없이 시작하고 반환할 때는 잠금을 잡고 있다. */
static uint32_t finish(kw_trig_t *t, kw_trig_job_t *j)
{
    uint32_t key = kw_spin_lock(&t->lock);
    kw_key_t k;

    if ((j->state & JOB_WAIT) == 0u) {
        end(t, j);
        return key;
    }
    kw_spin_unlock(&t->lock, key);          /* a thread waits: the order of the locks is the kernel's first
                                             * 대기 스레드가 있어 커널 잠금을 먼저 잡아야 한다 */
    k = kw_lock();
    kw_raw_lock(&t->lock);
    end(t, j);
    wake(t, j);                             /* takes no look at *j, which may be idle
                                             * *j는 이미 유휴 상태일 수 있어 확인하지 않는다 */
    kw_raw_unlock(&t->lock);
    kw_unlock(k);
    return kw_spin_lock(&t->lock);
}

/* Take the jobs of the frame that starts out of the line. Lock held.
 * 시작하는 프레임의 작업을 대기열에서 꺼낸다. 잠금을 잡은 상태다. */
static void collect(kw_trig_t *t, uint32_t frame)
{
    uint32_t groups = groups_on(t);
    kw_trig_job_t *j;

    t->hint[0] = t->hint[1] = NULL;         /* they were about this frame / 이 프레임에 관한 정보였다 */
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
 * in the same hold of the lock in which the next one is taken.
 * ISR 단계의 작업을 실행한다. `first`이면 KW_TRIG_F_FIRST가 설정된 작업을, 아니면 남은 작업을 모두 실행한다. 다음 작업을
 * 꺼내는 잠금 구간 안에서 이전 작업을 대기열에 다시 넣는다. */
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
    c->ent = NULL;                          /* the last job may be somebody else's memory by now
                                             * 마지막 작업의 메모리는 이미 다른 소유자에게 넘어갔을 수 있다 */
}

#if KW_CFG_TRIG_SOFT
/* ---- the soft stage ----------------------------------------------------
 * 소프트 단계 */
/* A test lets a frame start wherever the soft stage does not hold the lock.
 * 테스트에서 소프트 단계가 잠금을 잡지 않은 어느 지점에서든 프레임을 시작시킨다. */
#ifdef KW_TRIG_SEAM
extern void kw_trig_seam(void);
#else
#define kw_trig_seam() ((void)0)
#endif

/* Whether the work of c->frame may start now: 0, or the reason why it is late. Fills in c->late and c->t0.
 * c->frame의 작업을 지금 시작할 수 있으면 0, 늦었으면 그 이유를 반환한다. c->late와 c->t0를 채운다. */
static int lateness(const kw_trig_t *t, kw_trig_ctx_t *c)
{
    c->t0 = kw_arch_load(&t->t0);           /* before the frame number: kw_trig_fire() comes in on this core and stores t0 first,
                                             * so a frame that starts between the two loads shows in `late` and cannot lend its
                                             * t0 to the deadline of the frame before
                                             * 프레임 번호보다 먼저 읽는다. 이 코어에서 kw_trig_fire()가 들어오면 t0부터
                                             * 저장하므로 두 번 읽는 사이에 프레임이 시작돼도 `late`에 반영되고 새 t0가 이전
                                             * 프레임의 기한 계산에 쓰이지 않는다. */
    c->late = kw_arch_load(&t->seq) - c->frame;
    if (c->late != 0u) {
        c->t0 = kw_arch_load(&t->t0);       /* of the last fire, as kw_trig_ctx_t says
                                             * kw_trig_ctx_t에 명시된 대로 마지막 트리거 발생 시점의 값 */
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

/* The SOFT entries of the list of a frame, c->frame.
 * 프레임 c->frame 목록의 SOFT 항목이다. */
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

/* One turn of a trigger.
 * 트리거 한 번의 처리 차례다. */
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
            j = NULL;                       /* the rest came later: another trigger may be first
                                             * 나머지는 나중에 들어와 다른 트리거가 먼저일 수 있다 */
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
        c.frame = t->soft_set[0].frame = j->due;        /* the job may get another frame while it runs
                                                         * 작업이 실행 중에 다른 프레임을 배정받을 수 있다 */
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
#endif /* KW_CFG_TRIG_SOFT / KW_CFG_TRIG_SOFT 조건 끝 */

/* A replacement for the next frame counts at once if no frame runs: the old list is free, and nobody looks at what t->set
 * points to. Lock held.
 * 실행 중인 프레임이 없으면 다음 프레임의 교체가 즉시 적용된다. 이전 목록은 해제해도 되고 아무도 t->set이 가리키는 내용을
 * 확인하지 않는다. 잠금을 잡은 상태다. */
static int replaced(const kw_trig_t *t)
{
    return t->has_next != 0u && t->done == t->seq && t->next_from == t->seq + 1u;
}

/* Whatever comes later must not bring the old list back. Lock held.
 * 이후 어떤 요청이 와도 이전 목록을 되살려서는 안 된다. 잠금을 잡은 상태다. */
static void settle(kw_trig_t *t)
{
    if (replaced(t)) {
        t->set = t->next_set;
        t->next_set = NULL;
        t->has_next = 0;
    }
}

#if KW_CFG_MODULES
/* ---- unload of a module -------------------------------------------------
 * 모듈 언로드 */
static int set_in(const kw_trig_set_t *set, uintptr_t lo, uintptr_t hi)
{
    return set != NULL && (KW_IN_RANGE(set) || KW_IN_RANGE(set->ent));
}

/* Take out of t what lies in the range. Returns the number of jobs, or -1 if something of the range is at work, and sets *gone
 * if t itself lies there and nothing in it is left. Kernel lock held.
 * t에서 지정한 범위에 속한 항목을 제거한다. 작업 수를 반환하고 범위 내에서 실행 중인 것이 있으면 -1을 반환한다. t 자체가
 * 범위에 있고 남은 것이 없으면 *gone을 설정한다. 커널 잠금을 잡은 상태다. */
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
    from[3] = t->busy[0];                   /* these two are in no list, or in one because they were posted again
                                             * 이 둘은 목록에 없거나 다시 등록해 목록에 들어가 있다 */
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
        t->next_set = NULL;                 /* the list before it still ends in that frame
                                             * 그 앞의 목록은 여전히 해당 프레임에서 끝난다 */
    if (set_in(t->soft_set[1].set, lo, hi))
        t->soft_set[1].set = NULL;          /* it has not begun / 아직 시작하지 않았다 */
    if (set_in(t->soft_set[0].set, lo, hi))
        at_work = 1;
    if (!replaced(t) && set_in(t->set, lo, hi)) {
        if ((t->stage & STAGE_ISR) != 0u)
            at_work = 1;                    /* it stays, else the next call could not see that it is in use
                                             * 그대로 둔다. 그래야 다음 호출이 사용 중임을 알 수 있다. */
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

    for (;;) {                              /* the locks are free between two triggers
                                             * 트리거 하나를 처리하고 다음으로 가는 사이에는 잠금을 푼다 */
        kw_key_t key = kw_lock();
        kw_trig_t *t;
        int r, gone;

        kw_raw_lock(&reg_lock);
        t = *reg_find(last);
        t = t != NULL ? t->reg_next : reg_first;        /* `last` was taken out meanwhile: once more from the start
                                                         * 그사이에 `last`가 빠졌으므로 처음부터 다시 시작한다 */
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
#endif /* KW_CFG_MODULES / KW_CFG_MODULES 조건 끝 */

/* ---- the frame ---------------------------------------------------------
 * 프레임 */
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
    /* The frame is closed here, in one hold of the lock: who had the lock before is in, who gets it later is late.
     * 잠금을 한 번 잡은 동안 여기서 프레임 등록을 마감한다. 먼저 잠금을 잡은 쪽은 포함되고 나중에 잡은 쪽은 늦은 것이다. */
    c.frame++;
    if (t->has_next != 0u && (int32_t)(c.frame - t->next_from) >= 0) {
        t->set = t->next_set;
        t->has_next = 0;
    }
    set = t->set;                           /* the whole frame runs with this one, whatever kw_trig_set_swap() does
                                             * kw_trig_set_swap()이 어떻게 동작하든 프레임 전체에 이것을 쓴다 */
#if KW_CFG_TRIG_SOFT
    overrun = t->stage != 0u;
    if (overrun)
        STAT(t->stats.overrun++);
    if (set != NULL && set->n_soft != 0u) {
        lost = t->soft_set[1].set;          /* of an earlier frame, whose turn has not come
                                             * 아직 차례가 오지 않은 이전 프레임의 것 */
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
    if (overrun) {                          /* these two are about earlier frames / 이 두 항목은 이전 프레임에 관한 것이다 */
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
 * a replacement for a later frame, which would keep it in use, is refused. Lock held.
 * 현재 실행 중인 프레임을 끝으로 이 목록의 사용이 끝나는지 확인한다. 그렇다면 이미 호출자에게 그 뒤에는 메모리를 해제해도
 * 된다고 알렸으므로 목록을 계속 쓰게 되는 이후 프레임의 교체 요청은 거부한다. 잠금을 잡은 상태다. */
static int ends_now(const kw_trig_t *t)
{
    return t->has_next != 0u && t->done != t->seq && t->next_from == t->seq + 1u;
}

/* Replace the standing list in `frame`, which has not started. Lock held.
 * 아직 시작되지 않은 `frame`에서 상시 목록을 교체한다. 잠금을 잡은 상태다. */
static void replace(kw_trig_t *t, const kw_trig_set_t *set, uint32_t frame)
{
    settle(t);                              /* one that is in force already is not taken back
                                             * 이미 적용된 교체는 취소하지 않는다 */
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

/* ---- bundles -----------------------------------------------------------
 * 작업 묶음 */
/* The jobs of a bundle are chained by their own links, in the order of the line: it is put there in two pieces. The first job of
 * a piece points back to itself, which no job does that is in a list of the trigger, was taken out of one or was prepared again.
 * A job that the kernel may put into the line by itself (JOB_SEAT) cannot be in a bundle, because that would use the same links.
 * 묶음의 작업들은 자체 링크를 사용해 대기열 순서대로 연결하며 두 부분으로 나눠 삽입한다. 각 부분의 첫 작업은 이전 작업으로
 * 자신을 가리킨다. 트리거 목록에 있거나 거기서 꺼냈거나 다시 초기화한 작업에는 이런 표시가 없다. 커널이 스스로 대기열에 다시
 * 넣을 수 있는 작업(JOB_SEAT)은 같은 링크를 쓰므로 묶음에 넣을 수 없다. */

/* Whether nobody but the caller uses the links of j. It can be asked without the lock: only a call that posts j makes it false.
 * The other half is set_free(): who writes the links after this has a barrier in between.
 * 호출자만 j의 링크를 쓰는지 확인한다. j를 등록하는 호출만 거짓으로 바꿀 수 있어 잠금 없이 확인해도 된다. 반대쪽 처리는
 * set_free()다. 이후 링크를 쓰는 쪽은 그사이에 장벽을 둔다. */
static int links_free(const kw_trig_t *t, const kw_trig_job_t *j)
{
    const kw_trig_t *o = owner(j);

    return o == NULL || (o == t && (*(const volatile uint8_t *)&j->state & ~(JOB_BUSY | JOB_WAIT)) == 0u);
}

/* Whether j is in a list of a trigger. Asked without the lock, so it is about a moment ago.
 * j가 트리거의 목록에 있는지 확인한다. 잠금 없이 확인하므로 바로 전 시점의 상태다. */
static int listed(const kw_trig_job_t *j)
{
    return (*(const volatile uint8_t *)&j->state & (JOB_LINE | JOB_RUN)) != 0u;
}

/* Look for the place of a bundle in a list that is sorted like the line, in one walk.
 *   whole   the bundle has repeated jobs, which count in every frame
 *   at      gets the jobs behind which its jobs without and with KW_TRIG_F_FIRST go; NULL: to the front
 *   once    for each stage how many jobs the bundle has that run once
 *   most    is raised to the number of such jobs in `frame`, those of the bundle included, or with `whole` in the fullest frame
 * 대기열과 같은 순서로 정렬된 목록을 한 번 순회해 묶음이 들어갈 위치를 찾는다. whole은 묶음에 매 프레임 집계하는 반복 작업이
 * 있다는 뜻이다. at은 KW_TRIG_F_FIRST가 없는 작업과 있는 작업을 각각 어느 작업 뒤에 넣을지 받는다. NULL이면 맨 앞이다. once는
 * 단계별로 묶음에 있는 일회성 작업 수다. most는 묶음까지 포함해 `frame`의 일회성 작업 수까지 올린다. `whole`이면 가장 많이 찬
 * 프레임을 기준으로 한다. */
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
 * to no other job, see take(); and if it is the first or the only one, it has lost the mark of the first job. Lock held.
 * 묶음의 작업 연결이 kw_trig_txn_add()가 남긴 그대로이고 각 작업을 등록할 수 있는지 확인한다. 그사이 다른 호출이 하나를
 * 등록했다면 거기서 순회를 멈추므로 묶음을 벗어나지 않는다. 목록에 있는 동안은 상태로 알 수 있고 꺼내면 다른 작업을 가리키지
 * 않는다(take() 참고). 첫 작업이거나 유일한 작업이면 첫 작업 표시가 없어진다. 잠금을 잡은 상태다. */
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

/* Post all jobs of a bundle, or none. With `now` it is for the soft stage of the frame whose ISR stage runs. Lock held.
 * 묶음의 모든 작업을 한꺼번에 등록하거나 하나도 등록하지 않는다. `now`이면 ISR 단계가 실행 중인 프레임의 소프트 단계를
 * 대상으로 한다. 잠금을 잡은 상태다. */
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
    /* What is in the line keeps the limits in every frame, so a stage for which the bundle has nothing passes.
     * 대기열은 모든 프레임에서 한도를 지키므로 묶음에 작업이 없는 단계는 그대로 통과한다. */
    if (most[0] + t->n_rep_hard + x->n_rep_hard > t->cfg->max_hard || most[1] + t->n_rep_soft + x->n_rep_soft > t->cfg->max_soft)
        return KW_ENOSPC;
    for (i = 0; i < 2u; i++) {              /* both may go behind the same job: the first ones come last
                                             * 두 부분이 같은 작업 뒤에 들어갈 수 있어 앞쪽 작업들을 나중에 넣는다 */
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

    /* If another call has posted a job of the bundle, its links lead into a list of the trigger: neither go there nor write.
     * 다른 호출이 묶음의 작업을 등록했으면 해당 링크가 트리거 목록으로 이어진다. 따라가거나 쓰지 않는다. */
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
    kw_smp_mb();                            /* the links are read and written after links_free() has given them
                                             * links_free()가 링크를 넘겨준 뒤 읽고 쓴다 */
    put(&x->h[i], &x->tl[i], j, x->tl[i]);
    if (x->h[i] == j)
        j->prev = j;                        /* the mark of the first job; splice() writes over it
                                             * 첫 작업 표시다. splice()가 덮어쓴다. */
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
 * kw_trig_init() covers the layout. A list leads to its entries, whose functions get the context: kw_trig_set_swap().
 * 트리거를 찾기만 하는 모듈은 포인터만 전달한다. 자체 트리거를 만드는 모듈은 그 메모리를 갖고 있으므로 kw_trig_init() 키에
 * 메모리 배치가 포함된다. 목록은 항목들을 가리키고 각 항목 함수가 문맥을 받는다(kw_trig_set_swap()). */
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
/* The layout of a job holds that of its entry; what a function of it is told is only behind a pointer.
 * 작업의 메모리 배치에는 해당 항목의 배치도 포함된다. 함수에 전달되는 정보는 포인터로만 연결된다. */
KW_EXPORT_ATTR(trig, kw_trig_job_init, kw_trig_job_init, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_post, kw_trig_post, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_post_in, kw_trig_post_in, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_cancel, kw_trig_cancel, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_job_wait, kw_trig_job_wait, "uses=kw_trig_ctx");
KW_EXPORT(trig, kw_trig_txn_begin);
KW_EXPORT_ATTR(trig, kw_trig_txn_add, kw_trig_txn_add, "uses=kw_trig_ctx");
KW_EXPORT_ATTR(trig, kw_trig_txn_set, kw_trig_txn_set, "uses=kw_trig_ent,kw_trig_ctx");
KW_EXPORT(trig, kw_trig_txn_commit);
