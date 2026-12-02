/* kw-rtos synchronization objects: semaphore, mutex, event flags,
 * message queue, fixed-block pool. */
#include <string.h>
#include "kw_internal.h"

/* ---- semaphore --------------------------------------------------------- */
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max)
{
    kw_list_init(&s->waitq);
    kw_list_init(&s->pollq);
    s->nwait = 0;
    s->max = max ? max : 0xFFFFFFFFu;
    s->count = initial > s->max ? s->max : initial;
}

/* Fast paths use only atomic operations on the count. The kernel lock is
 * needed just to block and to wake. The two sides cannot miss each other:
 * a taker announces itself in nwait BEFORE its last look at the count, and
 * a giver raises the count BEFORE it looks at nwait, so at least one of
 * them sees the other. A taker arriving while tokens are free may get one
 * ahead of threads already queued. */
static int sem_try_take(kw_sem_t *s)
{
    uint32_t c = __atomic_load_n(&s->count, __ATOMIC_SEQ_CST);
    while (c)
        if (__atomic_compare_exchange_n(&s->count, &c, c - 1u, 0,
                                        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            return 1;
    return 0;
}

int kw_sem_take(kw_sem_t *s, uint32_t timeout)
{
    kw_thread_t *cur;
    kw_key_t key;
    int r;

    KW_PORT_POLL();
    if (sem_try_take(s))
        return KW_OK;
    if (timeout == KW_NO_WAIT)
        return KW_EAGAIN;
    if (kw_port_in_isr())
        return KW_EISR;

    key = kw_lock();
    (void)__atomic_add_fetch(&s->nwait, 1u, __ATOMIC_SEQ_CST);
    if (sem_try_take(s)) {
        (void)__atomic_sub_fetch(&s->nwait, 1u, __ATOMIC_SEQ_CST);
        kw_unlock(key);
        return KW_OK;
    }
    cur = kw_current();
    cur->wait_counter = &s->nwait;
    kw_wait_prepare(&s->waitq, timeout);
    r = kw_wait_commit(key);    /* KW_OK: a giver took a token for us */
    key = kw_lock();
    if (cur->wait_counter) {
        (void)__atomic_sub_fetch(&s->nwait, 1u, __ATOMIC_SEQ_CST);
        cur->wait_counter = NULL;
    }
    kw_unlock(key);
    return r;
}

int kw_sem_give(kw_sem_t *s)
{
    uint32_t c = __atomic_load_n(&s->count, __ATOMIC_SEQ_CST);
    kw_thread_t *w;
    kw_key_t key;

    do {
        if (c >= s->max)
            return KW_EAGAIN;
    } while (!__atomic_compare_exchange_n(&s->count, &c, c + 1u, 0,
                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    if (!__atomic_load_n(&s->nwait, __ATOMIC_SEQ_CST)) {
        KW_PORT_POLL();
        return KW_OK;           /* nobody to wake */
    }

    key = kw_lock();
    while ((w = kw_waitq_first(&s->waitq)) != NULL && sem_try_take(s))
        kw_unblock(w, KW_OK);
    kw_poll_notify(&s->pollq);
    kw_unlock(key);
    return KW_OK;
}

/* ---- mutex ------------------------------------------------------------- */
void kw_mutex_init(kw_mutex_t *m)
{
    kw_list_init(&m->waitq);
    m->owner = NULL;
    m->nest = 0;
    m->next_owned = NULL;
}

static void mutex_own(kw_mutex_t *m, kw_thread_t *t)
{
    m->owner = t;
    m->nest = 1;
    m->next_owned = t->owned;
    t->owned = m;
}

static void mutex_disown(kw_mutex_t *m, kw_thread_t *t)
{
    kw_mutex_t **pp = &t->owned;
    while (*pp && *pp != m)
        pp = &(*pp)->next_owned;
    if (*pp)
        *pp = m->next_owned;
    m->next_owned = NULL;
}

int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout)
{
    kw_key_t key;
    kw_thread_t *cur;
    int r;

    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    if (!m->owner) {
        mutex_own(m, cur);
        kw_unlock(key);
        return KW_OK;
    }
    if (m->owner == cur) {
        m->nest++;
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    kw_wait_prepare(&m->waitq, timeout);
    cur->blocked_on = m;
    kw_prio_update(m->owner);           /* priority inheritance */
    r = kw_wait_commit(key);
    if (r != KW_OK) {
        /* Gave up: the owner may no longer need the boosted priority. */
        key = kw_lock();
        if (m->owner)
            kw_prio_update(m->owner);
        kw_unlock(key);
    }
    return r;
}

int kw_mutex_unlock(kw_mutex_t *m)
{
    kw_key_t key;
    kw_thread_t *cur;

    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    if (m->owner != cur) {
        kw_unlock(key);
        return KW_EPERM;
    }
    if (--m->nest) {
        kw_unlock(key);
        return KW_OK;
    }
    kw_mutex_release_locked(m, cur);
    kw_unlock(key);
    return KW_OK;
}

void kw_mutex_release_locked(kw_mutex_t *m, kw_thread_t *cur)
{
    kw_thread_t *w;

    mutex_disown(m, cur);
    w = kw_waitq_first(&m->waitq);
    if (w) {
        /* Hand the mutex directly to the most urgent waiter. */
        kw_unblock(w, KW_OK);
        mutex_own(m, w);
        kw_prio_update(w);
    } else {
        m->owner = NULL;
        m->nest = 0;
    }
    kw_prio_update(cur);                /* drop inherited priority */
}

/* ---- read-write lock --------------------------------------------------- */
void kw_rwlock_init(kw_rwlock_t *l)
{
    kw_list_init(&l->rq);
    kw_list_init(&l->wq);
    l->readers = 0;
    l->writer = NULL;
}

/* The lock is free of writers: let every waiting reader in. */
static void rw_admit_readers(kw_rwlock_t *l)
{
    while (!kw_list_empty(&l->rq)) {
        l->readers++;
        kw_unblock(kw_waitq_first(&l->rq), KW_OK);
    }
}

int kw_rwlock_read_lock(kw_rwlock_t *l, uint32_t timeout)
{
    kw_key_t key;

    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (!l->writer && kw_list_empty(&l->wq)) {     /* waiting writers go first */
        l->readers++;
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    kw_wait_prepare(&l->rq, timeout);
    return kw_wait_commit(key);         /* the releaser counted us in */
}

int kw_rwlock_write_lock(kw_rwlock_t *l, uint32_t timeout)
{
    kw_key_t key;
    int r;

    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (!l->writer && !l->readers) {
        l->writer = kw_current();
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    kw_wait_prepare(&l->wq, timeout);
    r = kw_wait_commit(key);            /* on success the releaser made us writer */
    if (r != KW_OK) {
        /* We gave up. Readers that queued behind us may enter now. */
        key = kw_lock();
        if (!l->writer && kw_list_empty(&l->wq))
            rw_admit_readers(l);
        kw_unlock(key);
    }
    return r;
}

int kw_rwlock_unlock(kw_rwlock_t *l)
{
    kw_key_t key;
    kw_thread_t *w;

    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (l->writer == kw_current()) {
        l->writer = NULL;
    } else if (!l->writer && l->readers) {
        l->readers--;
    } else {
        kw_unlock(key);
        return KW_EPERM;
    }
    if (!l->readers) {
        w = kw_waitq_first(&l->wq);
        if (w) {
            l->writer = w;              /* hand over to the next writer */
            kw_unblock(w, KW_OK);
        } else {
            rw_admit_readers(l);
        }
    }
    kw_unlock(key);
    return KW_OK;
}

/* ---- condition variable ------------------------------------------------ */
void kw_cond_init(kw_cond_t *c)
{
    kw_list_init(&c->waitq);
}

int kw_cond_wait(kw_cond_t *c, kw_mutex_t *m, uint32_t timeout)
{
    kw_key_t key;
    kw_thread_t *cur;
    uint32_t nest;
    int r;

    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    if (m->owner != cur) {
        kw_unlock(key);
        return KW_EPERM;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    nest = m->nest;
    /* Release and start waiting under one kernel lock hold: a signal sent
     * after the mutex is free cannot be missed. */
    kw_mutex_release_locked(m, cur);
    kw_wait_prepare(&c->waitq, timeout);
    r = kw_wait_commit(key);
    (void)kw_mutex_lock(m, KW_FOREVER);
    m->nest = nest;
    return r;
}

int kw_cond_signal(kw_cond_t *c)
{
    kw_key_t key = kw_lock();
    kw_thread_t *w = kw_waitq_first(&c->waitq);
    if (w)
        kw_unblock(w, KW_OK);
    kw_unlock(key);
    return KW_OK;
}

int kw_cond_broadcast(kw_cond_t *c)
{
    kw_key_t key = kw_lock();
    while (!kw_list_empty(&c->waitq))
        kw_unblock(kw_waitq_first(&c->waitq), KW_OK);
    kw_unlock(key);
    return KW_OK;
}

/* ---- event flags ------------------------------------------------------- */
void kw_evt_init(kw_evt_t *e)
{
    kw_list_init(&e->waitq);
    kw_list_init(&e->pollq);
    e->bits = 0;
}

static int evt_match(uint32_t have, uint32_t want, uint8_t opt)
{
    uint32_t got = have & want;
    return (opt & KW_EVT_ALL) ? got == want : got != 0;
}

int kw_evt_set(kw_evt_t *e, uint32_t bits)
{
    kw_key_t key = kw_lock();
    uint32_t consumed = 0;
    kw_node_t *n = e->waitq.next;

    e->bits |= bits;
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
    kw_unlock(key);
    return KW_OK;
}

int kw_evt_clear(kw_evt_t *e, uint32_t bits)
{
    kw_key_t key = kw_lock();
    e->bits &= ~bits;
    kw_unlock(key);
    return KW_OK;
}

int kw_evt_wait(kw_evt_t *e, uint32_t bits, uint8_t opt, uint32_t timeout,
                uint32_t *out)
{
    kw_key_t key;
    kw_thread_t *cur;
    int r;

    if (!bits)
        return KW_EINVAL;
    key = kw_lock();
    if (evt_match(e->bits, bits, opt)) {
        uint32_t got = e->bits & bits;
        if (opt & KW_EVT_CLEAR)
            e->bits &= ~got;
        kw_unlock(key);
        if (out)
            *out = got;
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    if (kw_port_in_isr()) {
        kw_unlock(key);
        return KW_EISR;
    }
    cur = kw_current();
    cur->wait_bits = bits;
    cur->wait_opt = opt;
    kw_wait_prepare(&e->waitq, timeout);
    r = kw_wait_commit(key);
    if (r == KW_OK && out)
        *out = cur->wait_bits;
    return r;
}

/* ---- message queue ----------------------------------------------------- */
void kw_msgq_init(kw_msgq_t *q, void *buf, uint32_t item_size, uint32_t cap)
{
    kw_list_init(&q->rq);
    kw_list_init(&q->sq);
    kw_list_init(&q->pollq);
    q->buf = (uint8_t *)buf;
    q->item = item_size;
    q->cap = cap;
    q->count = q->head = q->tail = 0;
}

static void msgq_put(kw_msgq_t *q, const void *item)
{
    memcpy(q->buf + q->tail * q->item, item, q->item);
    q->tail = (q->tail + 1 == q->cap) ? 0 : q->tail + 1;
    q->count++;
}

int kw_msgq_send(kw_msgq_t *q, const void *item, uint32_t timeout)
{
    kw_key_t key = kw_lock();
    kw_thread_t *r = kw_waitq_first(&q->rq);

    if (r) {                            /* hand over to a waiting receiver */
        memcpy(r->wait_data, item, q->item);
        kw_unblock(r, KW_OK);
        kw_unlock(key);
        return KW_OK;
    }
    if (q->count < q->cap) {
        msgq_put(q, item);
        kw_poll_notify(&q->pollq);
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    if (kw_port_in_isr()) {
        kw_unlock(key);
        return KW_EISR;
    }
    kw_current()->wait_data = (void *)(uintptr_t)item;
    kw_wait_prepare(&q->sq, timeout);
    return kw_wait_commit(key);
}

int kw_msgq_recv(kw_msgq_t *q, void *item, uint32_t timeout)
{
    kw_key_t key = kw_lock();

    if (q->count) {
        kw_thread_t *s;
        memcpy(item, q->buf + q->head * q->item, q->item);
        q->head = (q->head + 1 == q->cap) ? 0 : q->head + 1;
        q->count--;
        s = kw_waitq_first(&q->sq);
        if (s) {                        /* room now: admit a blocked sender */
            msgq_put(q, s->wait_data);
            kw_unblock(s, KW_OK);
        }
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    if (kw_port_in_isr()) {
        kw_unlock(key);
        return KW_EISR;
    }
    kw_current()->wait_data = item;
    kw_wait_prepare(&q->rq, timeout);
    return kw_wait_commit(key);
}

int kw_msgq_peek(kw_msgq_t *q, void *item)
{
    kw_key_t key = kw_lock();
    int r = KW_EAGAIN;
    if (q->count) {
        memcpy(item, q->buf + q->head * q->item, q->item);
        r = KW_OK;
    }
    kw_unlock(key);
    return r;
}

void kw_msgq_purge(kw_msgq_t *q)
{
    kw_key_t key = kw_lock();
    q->count = q->head = q->tail = 0;
    while (!kw_list_empty(&q->sq))
        kw_unblock(kw_waitq_first(&q->sq), KW_EAGAIN);
    kw_unlock(key);
}

uint32_t kw_msgq_count(kw_msgq_t *q)
{
    kw_key_t key = kw_lock();
    uint32_t n = q->count;
    kw_unlock(key);
    return n;
}

/* ---- fixed-block pool -------------------------------------------------- */
int kw_pool_init(kw_pool_t *p, void *mem, uint32_t blk_size, uint32_t nblk)
{
    uint32_t i;
    uint8_t *b = (uint8_t *)mem;

    if (!p || !mem || blk_size < sizeof(void *) ||
        (blk_size & (sizeof(void *) - 1)) ||
        ((uintptr_t)mem & (sizeof(void *) - 1)))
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

/* The pool has its own lock: allocating never contends with the scheduler. */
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
