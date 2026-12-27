/* kw-rtos synchronization objects: semaphore, mutex, event flags,
 * message queue, fixed-block pool.
 * kw-rtos 동기화 객체다. 세마포어, mutex, 이벤트 플래그, 메시지 큐와 고정 블록 풀을 제공한다. */
#include <string.h>
#include "kw_internal.h"

/* The calls that a program makes most often are in two parts: what is done at once under the object's own lock, and the rest in a
 * function of its own (KW_SLOW). So the first part needs few registers and saves none for the second one.
 * 프로그램이 자주 쓰는 호출은 두 부분으로 나눈다. 객체 전용 잠금을 잡고 바로 처리하는 부분과 나머지를 처리하는 별도
 * 함수(KW_SLOW)다. 덕분에 첫 부분은 레지스터가 적게 들고 두 번째 부분을 위해 레지스터를 저장할 필요가 없다. */

/* ---- semaphore ---------------------------------------------------------
 * 세마포어 */
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max)
{
    kw_list_init(&s->waitq);
    kw_list_init(&s->pollq);
    s->nwait = 0;
    s->lock.locked = 0;
    s->max = max ? max : 0xFFFFFFFFu;
    s->count = initial > s->max ? s->max : initial;
}

/* Like every other object: the count changes under the semaphore's own lock,
 * and on the fast path only while nobody waits (nwait == 0). When somebody
 * does, give and take meet under the kernel lock and a token goes straight to
 * the first blocked taker. So a give is refused only when the count is at its
 * maximum and no taker is blocked.
 * 다른 객체처럼 세마포어 자체 잠금을 잡고 개수를 바꾼다. 빠른 경로에서는 대기자가 없을 때(nwait == 0)만 바꾼다. 대기자가
 * 있으면 주고받는 쪽이 커널 잠금 아래에서 만나 첫 대기자에게 토큰을 바로 건넨다. 따라서 토큰 수가 최댓값이고 받으려는 대기자가
 * 없을 때만 주기를 거부한다. */
KW_SLOW int sem_take_slow(kw_sem_t *s, uint32_t timeout)
{
    kw_key_t key = kw_lock();

    kw_slow_enter(&s->lock, &s->nwait);
    if (s->count) {
        s->count--;
    } else if (timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&s->lock, &s->nwait);
        kw_unlock(key);
        return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
    } else {
        kw_wait_prepare(&s->waitq, timeout);
        return kw_wait_finish(key, &s->lock, &s->nwait);    /* KW_OK: a giver handed us a token
                                                             * KW_OK이면 주는 쪽이 토큰을 직접 건넸다 */
    }
    kw_slow_leave(&s->lock, &s->nwait);
    kw_unlock(key);
    return KW_OK;
}

int kw_sem_take(kw_sem_t *s, uint32_t timeout)
{
    uint32_t skey = kw_spin_lock(&s->lock);
    int r = KW_OK;

    if (kw_nwait(&s->nwait) || (!s->count && timeout != KW_NO_WAIT)) {  /* a giver may be handing a token over, or: wait
         * 주는 쪽이 토큰을 건네는 중일 수 있다. 아니면 기다린다. */
        kw_spin_unlock(&s->lock, skey);
        return sem_take_slow(s, timeout);
    }
    if (s->count)
        s->count--;
    else
        r = KW_EAGAIN;
    kw_spin_unlock(&s->lock, skey);
    return r;
}

KW_SLOW int sem_give_slow(kw_sem_t *s)
{
    kw_thread_t *w;
    kw_key_t key = kw_lock();
    int r = KW_OK;

    kw_slow_enter(&s->lock, &s->nwait);
    w = kw_waitq_first(&s->waitq);
    if (w) {
        kw_unblock(w, KW_OK);           /* the token is the taker's: count unchanged
                                         * 토큰은 받는 쪽의 것이므로 개수는 그대로다 */
    } else if (s->count < s->max) {
        s->count++;
        kw_poll_notify(&s->pollq);
    } else {
        r = KW_EAGAIN;
    }
    kw_slow_leave(&s->lock, &s->nwait);
    kw_unlock(key);
    return r;
}

int kw_sem_give(kw_sem_t *s)
{
    uint32_t skey = kw_spin_lock(&s->lock);
    int r = KW_OK;

    if (kw_nwait(&s->nwait)) {          /* somebody to wake / 깨울 스레드가 있다 */
        kw_spin_unlock(&s->lock, skey);
        return sem_give_slow(s);
    }
    if (s->count < s->max)
        s->count++;
    else
        r = KW_EAGAIN;
    kw_spin_unlock(&s->lock, skey);
    return r;
}

/* ---- mutex -------------------------------------------------------------
 * mutex 동기화 */
/* Uncontended lock and unlock use only the mutex's own lock. Priority
 * inheritance needs the kernel lock, and runs only when a thread actually
 * waits. A thread's `owned` list holds just the mutexes that have waiters
 * (m->linked), so the uncontended path never touches it.
 * 경합이 없을 때는 mutex를 잠그고 풀 때 자체 잠금만 사용한다. 우선순위 상속은 커널 잠금이 필요하고 스레드가 실제로 기다릴 때만
 * 수행한다. 스레드의 `owned` 목록에는 대기자가 있는 mutex(m->linked)만 들어가므로 경합 없는 경로에서는 이 목록에 접근하지
 * 않는다. */
void kw_mutex_init(kw_mutex_t *m)
{
    kw_list_init(&m->waitq);
    m->owner = NULL;
    m->nest = 0;
    m->next_owned = NULL;
    m->lock.locked = 0;
    m->nwait = 0;
    m->linked = 0;
}

static void mutex_link(kw_mutex_t *m, kw_thread_t *t)
{
    if (!m->linked) {
        m->next_owned = t->owned;
        t->owned = m;
        m->linked = 1;
    }
}

static void mutex_unlink(kw_mutex_t *m, kw_thread_t *t)
{
    kw_mutex_t **pp = &t->owned;
    if (!m->linked)
        return;
    while (*pp && *pp != m)
        pp = &(*pp)->next_owned;
    if (*pp)
        *pp = m->next_owned;
    m->next_owned = NULL;
    m->linked = 0;
}

/* m->lock held. A thread counts the mutexes it owns; for a blocked thread the one that hands a mutex over
 * does. kw_thread_scan_range() ends no thread whose count is not 0.
 * m->lock을 잡은 상태다. 각 스레드는 자신이 소유한 mutex 수를 센다. 대기 중인 스레드는 mutex를 넘기는 쪽이 대신 센다.
 * kw_thread_scan_range()는 이 수가 0이 아닌 스레드를 종료하지 않는다. */
static void mutex_own(kw_mutex_t *m, kw_thread_t *t)
{
    m->owner = t;
    m->nest = 1;
    t->mutexes++;
}

/* Somebody else owns it, or did a moment ago.
 * 다른 스레드가 소유하고 있거나 방금 전까지 소유했다. */
KW_SLOW int mutex_lock_slow(kw_mutex_t *m, uint32_t timeout)
{
    kw_key_t key = kw_lock();
    kw_thread_t *cur = kw_current();

    kw_slow_enter(&m->lock, &m->nwait);
    if (!m->owner) {                    /* released in the meantime / 그사이에 잠금이 풀렸다 */
        mutex_own(m, cur);
        kw_slow_leave(&m->lock, &m->nwait);
        kw_unlock(key);
        return KW_OK;
    }
    if (kw_noblock(key)) {
        kw_slow_leave(&m->lock, &m->nwait);
        kw_unlock(key);
        return KW_EISR;
    }
    kw_wait_prepare(&m->waitq, timeout);
    if (cur->waitq) {                   /* else it has been ended meanwhile and does not come back
                                         * 아니면 그사이에 종료되어 복귀하지 않는다 */
        cur->blocked_on = m;
        mutex_link(m, m->owner);
        kw_prio_update(m->owner);       /* priority inheritance / 우선순위 상속 */
    }
    return kw_wait_finish(key, &m->lock, &m->nwait);
}

void kw_mutex_waiter_left(kw_mutex_t *m)
{
    kw_thread_t *owner;

    kw_raw_lock(&m->lock);
    owner = m->owner;
    if (owner) {
        if (kw_list_empty(&m->waitq))   /* else kw_thread_exit() would believe that somebody waits
                                         * 그렇지 않으면 kw_thread_exit()이 대기자가 있다고 판단한다 */
            mutex_unlink(m, owner);
        kw_prio_update(owner);
    }
    kw_raw_unlock(&m->lock);
}

/* Neither call looks at nwait: a mutex on whose queue somebody waits is never free, because it is handed over
 * (kw_mutex_release_locked()), and it is linked to its owner from the first waiter on.
 * tests/emu/kwmutexmc.py checks these two functions in every state of a model.
 * 두 호출 모두 nwait를 보지 않는다. 대기 큐에 스레드가 있는 mutex는 직접 넘겨주므로(kw_mutex_release_locked()) 항상 잠긴
 * 상태이며 첫 대기자가 생길 때부터 소유자와 연결된다. tests/emu/kwmutexmc.py가 모델의 모든 상태에서 두 함수를 검사한다. */
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout)
{
    kw_thread_t *cur;
    uint32_t skey;
    int r = KW_OK;

    if (kw_arch_in_isr())
        return KW_EISR;
    skey = kw_spin_lock(&m->lock);
    cur = kw_current();
    if (!m->owner) {
        mutex_own(m, cur);
    } else if (m->owner == cur) {
        m->nest++;
    } else if (timeout == KW_NO_WAIT) {
        r = KW_EAGAIN;
    } else {
        kw_spin_unlock(&m->lock, skey);
        return mutex_lock_slow(m, timeout);
    }
    kw_spin_unlock(&m->lock, skey);
    return r;
}

/* The mutex is linked to its owner `cur`, the caller, who gives it to the first waiter and drops its boost.
 * mutex는 소유자이자 호출자인 `cur`에 연결돼 있다. 호출자는 첫 대기자에게 넘겨주고 올려 둔 우선순위를 내린다. */
KW_SLOW void mutex_unlock_slow(kw_mutex_t *m, kw_thread_t *cur)
{
    kw_key_t key = kw_lock();

    kw_slow_enter(&m->lock, &m->nwait);
    kw_mutex_release_locked(m, cur);
    kw_slow_leave(&m->lock, &m->nwait);
    kw_unlock(key);
}

int kw_mutex_unlock(kw_mutex_t *m)
{
    kw_thread_t *cur;
    uint32_t skey;

    if (kw_arch_in_isr())
        return KW_EISR;
    skey = kw_spin_lock(&m->lock);
    cur = kw_current();
    if (m->owner != cur) {
        kw_spin_unlock(&m->lock, skey);
        return KW_EPERM;
    }
    if (m->nest > 1u) {
        m->nest--;
        kw_spin_unlock(&m->lock, skey);
        return KW_OK;
    }
    if (m->linked) {                    /* somebody waits, or did; who is about to wait finds the mutex free
                                         * 대기자가 있거나 있었다. 이제 기다리려는 스레드는 mutex가 풀린 것을 확인한다. */
        kw_spin_unlock(&m->lock, skey);
        mutex_unlock_slow(m, cur);
    } else {                            /* nobody waits, no boost / 대기자가 없어 우선순위도 올리지 않는다 */
        m->owner = NULL;
        m->nest = 0;
        cur->mutexes--;
        kw_spin_unlock(&m->lock, skey);
    }
#if KW_CFG_MODULES
    /* kw_thread_scan_range() has met this thread with a mutex in its hands: it goes now, in kw_sched_swap(). To
     * repeat the scan would not do: a thread that takes and releases a mutex in a loop can run in step with the
     * tick, and then every scan meets it at the same place.
     * kw_thread_scan_range()가 이 스레드가 mutex를 잡은 것을 봤다. 이제 kw_sched_swap()에서 종료한다. 검사만 반복해서는 안
     * 된다. mutex를 반복해서 잡고 푸는 스레드가 tick 주기와 맞물리면 매번 같은 지점에서 검사하게 될 수 있다. */
    if (cur->abort_req)
        kw_thread_yield();
#endif
    return KW_OK;
}

void kw_mutex_release_locked(kw_mutex_t *m, kw_thread_t *cur)
{
    kw_thread_t *w;

    mutex_unlink(m, cur);
    cur->mutexes--;
    w = kw_waitq_first(&m->waitq);
    if (w) {
        /* Hand the mutex directly to the most urgent waiter.
         * 우선순위가 가장 높은 대기자에게 mutex를 직접 넘긴다. */
        kw_unblock(w, KW_OK);
        mutex_own(m, w);
        if (!kw_list_empty(&m->waitq))
            mutex_link(m, w);
        kw_prio_update(w);
    } else {
        m->owner = NULL;
        m->nest = 0;
    }
    kw_prio_update(cur);                /* drop inherited priority / 상속받은 우선순위를 해제한다 */
}

void kw_mutex_abandon(kw_mutex_t *m, kw_thread_t *t)
{
    kw_key_t key = kw_lock();

    kw_slow_enter(&m->lock, &m->nwait);
    if (m->owner == t)
        kw_mutex_release_locked(m, t);
    kw_slow_leave(&m->lock, &m->nwait);
    kw_unlock(key);
}

int kw_mutex_idle(kw_mutex_t *m)
{
    uint32_t skey = kw_spin_lock(&m->lock);
    int idle = m->owner == NULL && !kw_nwait(&m->nwait);    /* the last access of a waiter is that it counts itself out
                                                             * 대기자가 자신을 대기자 수에서 빼는 것이 마지막 접근이다 */

    kw_spin_unlock(&m->lock, skey);
    return idle;
}

/* ---- read-write lock ---------------------------------------------------
 * 읽기·쓰기 잠금 */
void kw_rwlock_init(kw_rwlock_t *l)
{
    kw_list_init(&l->rq);
    kw_list_init(&l->wq);
    l->readers = 0;
    l->writer = NULL;
    l->lock.locked = 0;
    l->nwait = 0;
}

/* The lock is free of writers: let every waiting reader in.
 * 쓰기 스레드가 잠금을 잡고 있지 않으므로 기다리는 읽기 스레드를 모두 들여보낸다. */
static void rw_admit_readers(kw_rwlock_t *l)
{
    while (!kw_list_empty(&l->rq)) {
        l->readers++;
        kw_unblock(kw_waitq_first(&l->rq), KW_OK);
    }
}

void kw_rwlock_writer_left(kw_rwlock_t *l)
{
    kw_raw_lock(&l->lock);
    if (!l->writer && kw_list_empty(&l->wq))
        rw_admit_readers(l);            /* they had queued behind it / 해당 스레드 뒤에 줄을 섰다 */
    kw_raw_unlock(&l->lock);
}

int kw_rwlock_read_lock(kw_rwlock_t *l, uint32_t timeout)
{
    kw_key_t key;
    uint32_t skey;

    if (kw_arch_in_isr())
        return KW_EISR;
    skey = kw_spin_lock(&l->lock);
    if (!kw_nwait(&l->nwait)) {
        if (!l->writer) {
            l->readers++;
            kw_spin_unlock(&l->lock, skey);
            return KW_OK;
        }
        if (timeout == KW_NO_WAIT) {
            kw_spin_unlock(&l->lock, skey);
            return KW_EAGAIN;
        }
    }
    kw_spin_unlock(&l->lock, skey);

    key = kw_lock();
    kw_slow_enter(&l->lock, &l->nwait);
    if (!l->writer && kw_list_empty(&l->wq)) {     /* waiting writers go first / 대기 중인 쓰기 스레드가 먼저다 */
        l->readers++;
        kw_slow_leave(&l->lock, &l->nwait);
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&l->lock, &l->nwait);
        kw_unlock(key);
        return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
    }
    kw_wait_prepare(&l->rq, timeout);
    return kw_wait_finish(key, &l->lock, &l->nwait);    /* the releaser counted us in / 잠금을 푼 쪽에서 이미 우리를 집계했다 */
}

int kw_rwlock_write_lock(kw_rwlock_t *l, uint32_t timeout)
{
    kw_key_t key;
    kw_thread_t *cur;
    uint32_t skey;
    int r;

    if (kw_arch_in_isr())
        return KW_EISR;
    skey = kw_spin_lock(&l->lock);
    if (!kw_nwait(&l->nwait)) {
        if (!l->writer && !l->readers) {
            l->writer = kw_current();
            kw_spin_unlock(&l->lock, skey);
            return KW_OK;
        }
        if (timeout == KW_NO_WAIT) {
            kw_spin_unlock(&l->lock, skey);
            return KW_EAGAIN;
        }
    }
    kw_spin_unlock(&l->lock, skey);

    key = kw_lock();
    kw_slow_enter(&l->lock, &l->nwait);
    if (!l->writer && !l->readers) {
        l->writer = kw_current();
        kw_slow_leave(&l->lock, &l->nwait);
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&l->lock, &l->nwait);
        kw_unlock(key);
        return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
    }
    cur = kw_current();
    kw_wait_prepare(&l->wq, timeout);
    if (cur->waitq)                     /* else it has been ended meanwhile and does not come back
                                         * 아니면 그사이에 종료되어 복귀하지 않는다 */
        cur->wait_opt = KW_WAIT_WRITER;
    r = kw_wait_finish(key, &l->lock, &l->nwait);       /* KW_OK: we are the writer / KW_OK이면 이 스레드가 쓰기 잠금을 얻었다 */
    cur->wait_opt = 0;                  /* before this thread waits for anything else
                                         * 이 스레드가 다른 대기를 시작하기 전에 처리한다 */
    return r;
}

/* Give the lock up; the caller holds l->lock. Returns 0 or KW_EPERM.
 * 잠금을 반납한다. 호출자가 l->lock을 잡고 있다. 0 또는 KW_EPERM을 반환한다. */
static int rw_drop(kw_rwlock_t *l)
{
    if (l->writer == kw_current())
        l->writer = NULL;
    else if (!l->writer && l->readers)
        l->readers--;
    else
        return KW_EPERM;
    return KW_OK;
}

int kw_rwlock_unlock(kw_rwlock_t *l)
{
    kw_thread_t *w;
    kw_key_t key;
    uint32_t skey;
    int r;

    if (kw_arch_in_isr())
        return KW_EISR;
    skey = kw_spin_lock(&l->lock);
    if (!kw_nwait(&l->nwait)) {         /* nobody to hand over to / 넘겨줄 대상이 없다 */
        r = rw_drop(l);
        kw_spin_unlock(&l->lock, skey);
        return r;
    }
    kw_spin_unlock(&l->lock, skey);

    key = kw_lock();
    kw_slow_enter(&l->lock, &l->nwait);
    r = rw_drop(l);
    if (r == KW_OK && !l->readers && !l->writer) {
        w = kw_waitq_first(&l->wq);
        if (w) {
            l->writer = w;              /* hand over to the next writer / 다음 쓰기 스레드에 넘긴다 */
            kw_unblock(w, KW_OK);
        } else {
            rw_admit_readers(l);
        }
    }
    kw_slow_leave(&l->lock, &l->nwait);
    kw_unlock(key);
    return r;
}

/* ---- condition variable ------------------------------------------------
 * 조건 변수 */
void kw_cond_init(kw_cond_t *c)
{
    kw_list_init(&c->waitq);
    c->nwait = 0;
}

int kw_cond_wait(kw_cond_t *c, kw_mutex_t *m, uint32_t timeout)
{
    kw_key_t key;
    kw_thread_t *cur;
    uint32_t nest, skey;
    int r;

    if (kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    kw_slow_enter(&m->lock, &m->nwait);
    if (m->owner != cur || timeout == KW_NO_WAIT || kw_noblock(key)) {
        r = m->owner != cur ? KW_EPERM : timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
        kw_slow_leave(&m->lock, &m->nwait);
        kw_unlock(key);
        return r;
    }
    nest = m->nest;
    /* Announce ourselves while we still hold the mutex, then release it and
     * start waiting, all under one kernel lock hold: a thread that changes
     * the condition under the mutex and then signals cannot miss us.
     * 커널 잠금을 한 번 잡은 상태에서 mutex를 소유한 채 대기를 알리고 이어서 mutex를 풀고 대기를 시작한다. 이러면 mutex를 잡고
     * 조건을 변경한 뒤 신호를 보내는 스레드가 이 대기자를 놓칠 수 없다. */
    kw_nwait_inc(&c->nwait);
    kw_mutex_release_locked(m, cur);
    kw_slow_leave(&m->lock, &m->nwait);
    kw_wait_prepare(&c->waitq, timeout);
    r = kw_wait_finish(key, NULL, &c->nwait);
    if (kw_mutex_lock(m, KW_FOREVER) != KW_OK)
        return KW_EISR;                 /* not ours: nothing to restore / 소유한 적이 없어 복원할 것이 없다 */
    skey = kw_spin_lock(&m->lock);
    m->nest = nest;
    kw_spin_unlock(&m->lock, skey);
    return r;
}

int kw_cond_signal(kw_cond_t *c)
{
    kw_key_t key;
    kw_thread_t *w;

    if (!kw_nwait(&c->nwait)) {
        KW_ARCH_POLL();
        return KW_OK;                   /* nobody is waiting / 대기자가 없다 */
    }
    key = kw_lock();
    w = kw_waitq_first(&c->waitq);
    if (w)
        kw_unblock(w, KW_OK);
    kw_unlock(key);
    return KW_OK;
}

int kw_cond_broadcast(kw_cond_t *c)
{
    kw_key_t key;

    if (!kw_nwait(&c->nwait)) {
        KW_ARCH_POLL();
        return KW_OK;
    }
    key = kw_lock();
    while (!kw_list_empty(&c->waitq))
        kw_unblock(kw_waitq_first(&c->waitq), KW_OK);
    kw_unlock(key);
    return KW_OK;
}

/* ---- event flags -------------------------------------------------------
 * 이벤트 플래그 */
void kw_evt_init(kw_evt_t *e)
{
    kw_list_init(&e->waitq);
    kw_list_init(&e->pollq);
    e->bits = 0;
    e->lock.locked = 0;
    e->nwait = 0;
}

static int evt_match(uint32_t have, uint32_t want, uint8_t opt)
{
    uint32_t got = have & want;
    return (opt & KW_EVT_ALL) ? got == want : got != 0;
}

int kw_evt_set(kw_evt_t *e, uint32_t bits)
{
    uint32_t skey = kw_spin_lock(&e->lock);
    uint32_t consumed = 0;
    kw_node_t *n;
    kw_key_t key;

    if (!kw_nwait(&e->nwait)) {         /* nobody to wake / 깨울 대상이 없다 */
        e->bits |= bits;
        kw_spin_unlock(&e->lock, skey);
        return KW_OK;
    }
    kw_spin_unlock(&e->lock, skey);

    key = kw_lock();
    kw_slow_enter(&e->lock, &e->nwait);
    e->bits |= bits;                    /* not before: a waiter could take them and leave with the object
                                         * 더 일찍 하면 대기자가 비트를 가져간 뒤 객체까지 가져갈 수 있다 */
    n = e->waitq.next;
    while (n != &e->waitq) {
        kw_thread_t *t = KW_CONTAINER(n, kw_thread_t, node);
        n = n->next;
        if (evt_match(e->bits, t->wait_bits, t->wait_opt)) {
            uint32_t got = e->bits & t->wait_bits;
            if (t->wait_opt & KW_EVT_CLEAR)
                consumed |= got;
            t->wait_bits = got;
            kw_unblock(t, KW_OK);
        }
    }
    e->bits &= ~consumed;
    kw_poll_notify(&e->pollq);
    kw_slow_leave(&e->lock, &e->nwait);
    kw_unlock(key);
    return KW_OK;
}

int kw_evt_clear(kw_evt_t *e, uint32_t bits)
{
    uint32_t skey = kw_spin_lock(&e->lock);
    e->bits &= ~bits;
    kw_spin_unlock(&e->lock, skey);
    return KW_OK;
}

/* Take the bits if the wait is already satisfied. e->lock held.
 * 대기 조건이 이미 충족됐으면 비트를 가져간다. e->lock을 잡은 상태다. */
static int evt_try(kw_evt_t *e, uint32_t bits, uint8_t opt, uint32_t *out)
{
    uint32_t got;
    if (!evt_match(e->bits, bits, opt))
        return 0;
    got = e->bits & bits;
    if (opt & KW_EVT_CLEAR)
        e->bits &= ~got;
    if (out)
        *out = got;
    return 1;
}

int kw_evt_wait(kw_evt_t *e, uint32_t bits, uint8_t opt, uint32_t timeout,
                uint32_t *out)
{
    kw_thread_t *cur;
    kw_key_t key;
    uint32_t skey;
    int r;

    if (!bits)
        return KW_EINVAL;
    skey = kw_spin_lock(&e->lock);
    r = evt_try(e, bits, opt, out);
    kw_spin_unlock(&e->lock, skey);
    if (r)
        return KW_OK;
    if (timeout == KW_NO_WAIT)
        return KW_EAGAIN;

    key = kw_lock();
    kw_slow_enter(&e->lock, &e->nwait);
    r = evt_try(e, bits, opt, out);     /* set in the meantime? / 그사이에 비트가 설정됐는지 확인한다 */
    if (r || kw_noblock(key)) {
        kw_slow_leave(&e->lock, &e->nwait);
        kw_unlock(key);
        return r ? KW_OK : KW_EISR;
    }
    cur = kw_current();
    cur->wait_bits = bits;
    cur->wait_opt = (uint8_t)(opt & (KW_EVT_ALL | KW_EVT_CLEAR));    /* the kernel uses other bits: KW_WAIT_WRITER
         * 커널은 별도 비트 KW_WAIT_WRITER를 쓴다 */
    kw_wait_prepare(&e->waitq, timeout);
    r = kw_wait_finish(key, &e->lock, &e->nwait);
    if (r == KW_OK && out)
        *out = cur->wait_bits;
    return r;
}

/* ---- message queue -----------------------------------------------------
 * 메시지 큐 */
/* Without a division, which is a function of 270 bytes on a Cortex-M0. Of two factors below 2^32 whose product is, too, one is
 * below 2^16; with it the other one, rounded up to 2^16, must not exceed 2^32. So the last 64 Ki items short of 4 GiB are
 * refused as well.
 * Cortex-M0에서 270바이트짜리 함수가 필요한 나눗셈을 피한다. 두 인수가 모두 2^32 미만이고 곱도 그렇다면 하나는 2^16 미만이다.
 * 다른 쪽 인수를 2^16 단위로 올림한 뒤 두 수를 곱한 결과가 2^32를 넘지 않아야 한다. 이 때문에 4 GiB 직전의 마지막 64 Ki개
 * 항목도 거부된다. */
int kw_area_ok(const void *mem, uint32_t size, uint32_t n)
{
    uint32_t a = size < n ? size : n, b = size < n ? n : size;

    return mem && a <= 0xFFFFu && a * ((b >> 16) + 1u) <= 0x10000u && a * b <= UINTPTR_MAX - (uintptr_t)mem;
}

int kw_msgq_init(kw_msgq_t *q, void *buf, uint32_t item_size, uint32_t cap)
{
    if (!item_size || !kw_area_ok(buf, item_size, cap))
        cap = 0;                        /* always full, always empty: buf is never touched
                                         * 항상 가득 찬 동시에 비어 있다. buf에는 절대 접근하지 않는다. */
    kw_list_init(&q->rq);
    kw_list_init(&q->sq);
    kw_list_init(&q->pollq);
    q->buf = (uint8_t *)buf;
    q->item = item_size;
    q->cap = cap;
    q->count = q->head = q->tail = 0;
    q->lock.locked = 0;
    q->nwait = 0;
#if KW_CFG_MEM_STATS
    q->most = 0;
#endif
    return cap ? KW_OK : KW_EINVAL;
}

static void msgq_put(kw_msgq_t *q, const void *item)
{
    memcpy(q->buf + q->tail * q->item, item, q->item);
    q->tail = (q->tail + 1 == q->cap) ? 0 : q->tail + 1;
    q->count++;
#if KW_CFG_MEM_STATS
    if (q->count > q->most)
        q->most = q->count;
#endif
}

static void msgq_get(kw_msgq_t *q, void *item)
{
    memcpy(item, q->buf + q->head * q->item, q->item);
    q->head = (q->head + 1 == q->cap) ? 0 : q->head + 1;
    q->count--;
}

int kw_msgq_send(kw_msgq_t *q, const void *item, uint32_t timeout)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    kw_thread_t *r;
    kw_key_t key;

    if (!kw_nwait(&q->nwait)) {         /* no receiver or poller to wake / 깨울 수신자나 폴링 스레드가 없다 */
        int res = KW_OK;
        if (q->count < q->cap)
            msgq_put(q, item);
        else if (timeout == KW_NO_WAIT)
            res = KW_EAGAIN;
        else
            res = 1;                    /* full: have to wait / 가득 차서 기다려야 한다 */
        if (res <= 0) {
            kw_spin_unlock(&q->lock, skey);
            return res;
        }
    }
    kw_spin_unlock(&q->lock, skey);

    key = kw_lock();
    kw_slow_enter(&q->lock, &q->nwait);
    r = kw_waitq_first(&q->rq);
    if (r) {                            /* hand over to a waiting receiver / 대기 중인 수신자에게 직접 넘긴다 */
        memcpy(r->wait_data, item, q->item);
        kw_unblock(r, KW_OK);
    } else if (q->count < q->cap) {
        msgq_put(q, item);
        kw_poll_notify(&q->pollq);
    } else if (timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&q->lock, &q->nwait);
        kw_unlock(key);
        return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
    } else {
        kw_current()->wait_data = (void *)(uintptr_t)item;
        kw_wait_prepare(&q->sq, timeout);
        return kw_wait_finish(key, &q->lock, &q->nwait);
    }
    kw_slow_leave(&q->lock, &q->nwait);
    kw_unlock(key);
    return KW_OK;
}

int kw_msgq_recv(kw_msgq_t *q, void *item, uint32_t timeout)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    kw_thread_t *s;
    kw_key_t key;

    if (!kw_nwait(&q->nwait)) {         /* no blocked sender to admit / 받아들일 대기 송신자가 없다 */
        int res = KW_OK;
        if (q->count)
            msgq_get(q, item);
        else if (timeout == KW_NO_WAIT)
            res = KW_EAGAIN;
        else
            res = 1;                    /* empty: have to wait / 비어 있어 기다려야 한다 */
        if (res <= 0) {
            kw_spin_unlock(&q->lock, skey);
            return res;
        }
    }
    kw_spin_unlock(&q->lock, skey);

    key = kw_lock();
    kw_slow_enter(&q->lock, &q->nwait);
    if (q->count) {
        msgq_get(q, item);
        s = kw_waitq_first(&q->sq);
        if (s) {                        /* room now: admit a blocked sender / 공간이 생겨 대기 중인 송신자를 받아들인다 */
            msgq_put(q, s->wait_data);
            kw_unblock(s, KW_OK);
        }
    } else if (timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&q->lock, &q->nwait);
        kw_unlock(key);
        return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
    } else {
        kw_current()->wait_data = item;
        kw_wait_prepare(&q->rq, timeout);
        return kw_wait_finish(key, &q->lock, &q->nwait);
    }
    kw_slow_leave(&q->lock, &q->nwait);
    kw_unlock(key);
    return KW_OK;
}

int kw_msgq_peek(kw_msgq_t *q, void *item)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    int r = KW_EAGAIN;
    if (q->count) {
        memcpy(item, q->buf + q->head * q->item, q->item);
        r = KW_OK;
    }
    kw_spin_unlock(&q->lock, skey);
    return r;
}

void kw_msgq_purge(kw_msgq_t *q)
{
    kw_key_t key = kw_lock();
    kw_slow_enter(&q->lock, &q->nwait);
    q->count = q->head = q->tail = 0;
    while (!kw_list_empty(&q->sq))
        kw_unblock(kw_waitq_first(&q->sq), KW_EAGAIN);
    kw_slow_leave(&q->lock, &q->nwait);
    kw_unlock(key);
}

uint32_t kw_msgq_count(kw_msgq_t *q)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    uint32_t n = q->count;
    kw_spin_unlock(&q->lock, skey);
    return n;
}

/* ---- fixed-block pool --------------------------------------------------
 * 고정 블록 풀 */
int kw_pool_init(kw_pool_t *p, void *mem, uint32_t blk_size, uint32_t nblk)
{
    uint32_t i;
    uint8_t *b = (uint8_t *)mem;

    if (!p || blk_size < sizeof(void *) ||
        (blk_size & (sizeof(void *) - 1)) ||
        ((uintptr_t)mem & (sizeof(void *) - 1)) ||
        !kw_area_ok(mem, blk_size, nblk))
        return KW_EINVAL;
    p->lock.locked = 0;
    p->free = NULL;
    p->blk = blk_size;
    p->nfree = nblk;
    for (i = 0; i < nblk; i++) {
        *(void **)(void *)(b + i * blk_size) = p->free;
        p->free = b + i * blk_size;
    }
    return KW_OK;
}

/* The pool has its own lock: allocating never contends with the scheduler.
 * 풀에 전용 잠금이 있어 메모리 할당은 스케줄러와 경합하지 않는다. */
void *kw_pool_alloc(kw_pool_t *p)
{
    uint32_t key = kw_spin_lock(&p->lock);
    void *blk = p->free;
    if (blk) {
        p->free = *(void **)blk;
        p->nfree--;
    }
    kw_spin_unlock(&p->lock, key);
    return blk;
}

void kw_pool_free(kw_pool_t *p, void *blk)
{
    uint32_t key;
    if (!blk)
        return;
    key = kw_spin_lock(&p->lock);
    *(void **)blk = p->free;
    p->free = blk;
    p->nfree++;
    kw_spin_unlock(&p->lock, key);
}

/* ---- exports for loadable modules ------------------------------------------------------------------
 * 동적 모듈용 내보내기 항목 */
#include <kw/kw_export.h>
KW_EXPORT(kernel, kw_sem_init);
KW_EXPORT(kernel, kw_sem_take);
KW_EXPORT(kernel, kw_sem_give);
KW_EXPORT(kernel, kw_mutex_init);
KW_EXPORT(kernel, kw_mutex_lock);
KW_EXPORT(kernel, kw_mutex_unlock);
KW_EXPORT(kernel, kw_cond_init);
KW_EXPORT(kernel, kw_cond_wait);
KW_EXPORT(kernel, kw_cond_signal);
KW_EXPORT(kernel, kw_cond_broadcast);
KW_EXPORT(kernel, kw_evt_init);
KW_EXPORT(kernel, kw_evt_set);
KW_EXPORT(kernel, kw_evt_clear);
KW_EXPORT(kernel, kw_evt_wait);
KW_EXPORT(ipc, kw_msgq_init);
KW_EXPORT(ipc, kw_msgq_send);
KW_EXPORT(ipc, kw_msgq_recv);
KW_EXPORT(ipc, kw_msgq_count);
KW_EXPORT(ipc, kw_msgq_peek);
KW_EXPORT(ipc, kw_msgq_purge);
KW_EXPORT(ipc, kw_pool_init);
KW_EXPORT(ipc, kw_pool_alloc);
KW_EXPORT(ipc, kw_pool_free);
