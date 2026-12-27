/* kw-rtos data passing: queue (FIFO/LIFO), stack, pipe, mailbox, poll,
 * ring buffer.
 * kw-rtos의 데이터 전달 기능이다. 큐(FIFO/LIFO), 스택, 파이프, 메일박스, 폴링과 링 버퍼를 제공한다. */
#include <string.h>
#include "kw_internal.h"

/* Deadline helper for calls that may have to wait more than once.
 * 여러 번 대기할 수 있는 호출을 위한 기한 계산 함수다. */
struct deadline {
    int timed;
    kw_tick_t at;
};

static void deadline_set(struct deadline *d, uint32_t timeout)
{
    d->timed = timeout != KW_FOREVER;
    d->at = kw_now_locked() + timeout;
}

static int deadline_passed(const struct deadline *d)
{
    return d->timed && d->at <= kw_now_locked();
}

/* ---- queue -------------------------------------------------------------
 * 큐 */
#define LINK(item) (*(void **)(item))

void kw_queue_init(kw_queue_t *q)
{
    kw_list_init(&q->waitq);
    kw_list_init(&q->pollq);
    q->head = q->tail = NULL;
    q->lock.locked = 0;
    q->nwait = 0;
}

static void queue_link(kw_queue_t *q, void *item, int at_head)
{
    if (!q->head) {
        LINK(item) = NULL;
        q->head = q->tail = item;
    } else if (at_head) {
        LINK(item) = q->head;
        q->head = item;
    } else {
        LINK(item) = NULL;
        LINK(q->tail) = item;
        q->tail = item;
    }
}

static void *queue_pop(kw_queue_t *q)
{
    void *item = q->head;
    if (item) {
        q->head = LINK(item);
        if (!q->head)
            q->tail = NULL;
    }
    return item;
}

enum { AT_TAIL, AT_HEAD, KEEP };         /* KEEP: at the tail, also if a getter waits (kw_queue_append_keep())
                                          * KEEP이면 수신자가 기다려도 큐 끝에 둔다(kw_queue_append_keep()) */

/* Kernel lock held. In place in both callers: a function of its own costs an interrupt that submits work a stack frame more
 * (tests/emu/kernel/run_stack.py), and the second caller is only in images with delayed work.
 * 커널 잠금을 잡은 상태다. 두 호출 위치에 코드를 직접 넣는다. 별도 함수로 만들면 작업을 제출하는 인터럽트에 스택 프레임 하나가
 * 더 필요하고(tests/emu/kernel/run_stack.py), 두 번째 호출은 지연 작업을 쓰는 이미지에만 있기 때문이다. */
static inline __attribute__((always_inline)) void queue_insert_slow(kw_queue_t *q, void *item, int how)
{
    kw_thread_t *w;

    kw_slow_enter(&q->lock, &q->nwait);
    w = kw_waitq_first(&q->waitq);
    if (w && how != KEEP) {             /* hand over to a waiting getter / 대기 중인 수신자에게 직접 전달한다 */
        w->wait_data = item;
    } else {
        queue_link(q, item, how == AT_HEAD);
        kw_poll_notify(&q->pollq);
    }
    if (w)
        kw_unblock(w, KW_OK);
    kw_slow_leave(&q->lock, &q->nwait);
}

static void queue_insert(kw_queue_t *q, void *item, int how)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    int alone = !kw_nwait(&q->nwait);   /* no getter or poller to wake / 깨울 수신자나 폴링 중인 스레드가 없다 */
    kw_key_t key;

    if (alone)
        queue_link(q, item, how == AT_HEAD);
    kw_spin_unlock(&q->lock, skey);
    if (alone)
        return;

    key = kw_lock();
    queue_insert_slow(q, item, how);
    kw_unlock(key);
}

void kw_queue_append(kw_queue_t *q, void *item) { queue_insert(q, item, AT_TAIL); }
void kw_queue_prepend(kw_queue_t *q, void *item) { queue_insert(q, item, AT_HEAD); }
void kw_queue_append_keep(kw_queue_t *q, void *item) { queue_insert(q, item, KEEP); }
void kw_queue_append_keep_locked(kw_queue_t *q, void *item) { queue_insert_slow(q, item, KEEP); }

void *kw_queue_get(kw_queue_t *q, uint32_t timeout)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    void *item = queue_pop(q);          /* taking never needs to wake anyone / 꺼낼 때는 아무도 깨울 필요가 없다 */
    kw_thread_t *cur;
    kw_key_t key;

    kw_spin_unlock(&q->lock, skey);
    if (item || timeout == KW_NO_WAIT || kw_arch_in_isr())
        return item;

    key = kw_lock();
    kw_slow_enter(&q->lock, &q->nwait);
    item = queue_pop(q);                /* appended in the meantime? / 그사이에 추가됐는지 확인한다 */
    if (item) {
        kw_slow_leave(&q->lock, &q->nwait);
        kw_unlock(key);
        return item;
    }
    cur = kw_current();
    cur->wait_data = NULL;
    kw_wait_prepare(&q->waitq, timeout);
    return kw_wait_finish(key, &q->lock, &q->nwait) == KW_OK ? cur->wait_data : NULL;
}

void *kw_queue_peek(kw_queue_t *q)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    void *item = q->head;
    kw_spin_unlock(&q->lock, skey);
    return item;
}

int kw_queue_is_empty(kw_queue_t *q) { return kw_queue_peek(q) == NULL; }

int kw_queue_remove_locked(kw_queue_t *q, void *item)
{
    void *prev = NULL, *it;
    int r = KW_EINVAL;

    for (it = q->head; it; prev = it, it = LINK(it)) {
        if (it != item)
            continue;
        if (prev)
            LINK(prev) = LINK(it);
        else
            q->head = LINK(it);
        if (q->tail == it)
            q->tail = prev;
        r = KW_OK;
        break;
    }
    return r;
}

int kw_queue_remove(kw_queue_t *q, void *item)
{
    uint32_t skey = kw_spin_lock(&q->lock);
    int r = kw_queue_remove_locked(q, item);

    kw_spin_unlock(&q->lock, skey);
    return r;
}

/* ---- stack -------------------------------------------------------------
 * 스택 */
int kw_stack_init(kw_stack_t *s, uintptr_t *buf, uint32_t cap)
{
    if (!kw_area_ok(buf, sizeof(*buf), cap))
        cap = 0;                        /* always full, always empty: buf is never touched
                                         * 항상 가득 찬 동시에 비어 있다. buf에는 절대 접근하지 않는다. */
    kw_list_init(&s->waitq);
    s->base = buf;
    s->cap = cap;
    s->top = 0;
    s->lock.locked = 0;
    s->nwait = 0;
    return cap ? KW_OK : KW_EINVAL;
}

int kw_stack_push(kw_stack_t *s, uintptr_t value)
{
    uint32_t skey = kw_spin_lock(&s->lock);
    kw_thread_t *w;
    kw_key_t key;
    int r = KW_OK;

    if (!kw_nwait(&s->nwait)) {         /* nobody waiting to pop / 꺼내려고 기다리는 스레드가 없다 */
        if (s->top < s->cap)
            s->base[s->top++] = value;
        else
            r = KW_ENOMEM;
        kw_spin_unlock(&s->lock, skey);
        return r;
    }
    kw_spin_unlock(&s->lock, skey);

    key = kw_lock();
    kw_slow_enter(&s->lock, &s->nwait);
    w = kw_waitq_first(&s->waitq);
    if (w) {
        w->wait_data = (void *)value;
        kw_unblock(w, KW_OK);
    } else if (s->top < s->cap) {
        s->base[s->top++] = value;
    } else {
        r = KW_ENOMEM;
    }
    kw_slow_leave(&s->lock, &s->nwait);
    kw_unlock(key);
    return r;
}

int kw_stack_pop(kw_stack_t *s, uintptr_t *value, uint32_t timeout)
{
    uint32_t skey = kw_spin_lock(&s->lock);
    kw_thread_t *cur;
    kw_key_t key;
    int r, got = 0;

    if (s->top) {
        *value = s->base[--s->top];
        got = 1;
    }
    kw_spin_unlock(&s->lock, skey);
    if (got)
        return KW_OK;
    if (timeout == KW_NO_WAIT)
        return KW_EAGAIN;
    if (kw_arch_in_isr())
        return KW_EISR;

    key = kw_lock();
    kw_slow_enter(&s->lock, &s->nwait);
    if (s->top) {                       /* pushed in the meantime / 그사이에 값이 들어왔다 */
        *value = s->base[--s->top];
        kw_slow_leave(&s->lock, &s->nwait);
        kw_unlock(key);
        return KW_OK;
    }
    cur = kw_current();
    kw_wait_prepare(&s->waitq, timeout);
    r = kw_wait_finish(key, &s->lock, &s->nwait);
    if (r == KW_OK)
        *value = (uintptr_t)cur->wait_data;
    return r;
}

/* ---- pipe --------------------------------------------------------------
 * 파이프 */
int kw_pipe_init(kw_pipe_t *p, void *buf, uint32_t size)
{
    if (!kw_area_ok(buf, 1, size))
        size = 0;                        /* always full, always empty: buf is never touched
                                          * 항상 가득 찬 동시에 비어 있다. buf에는 절대 접근하지 않는다. */
    kw_list_init(&p->rq);
    kw_list_init(&p->wq);
    p->buf = (uint8_t *)buf;
    p->size = size;
    p->count = p->head = p->tail = 0;
    p->lock.locked = 0;
    p->nwait = 0;
    return size ? KW_OK : KW_EINVAL;
}

static void wake_all(kw_list_t *q)
{
    while (!kw_list_empty(q))
        kw_unblock(kw_waitq_first(q), KW_OK);
}

/* Copy in / out as much as fits. p->lock held. Return the byte count.
 * p->lock을 잡고 들어가는 만큼 복사해 넣거나 꺼낸다. 바이트 수를 반환한다. */
static uint32_t pipe_put(kw_pipe_t *p, const uint8_t *src, uint32_t len)
{
    uint32_t n = p->size - p->count, first;
    if (n > len)
        n = len;
    first = p->size - p->tail;
    if (first > n)
        first = n;
    memcpy(p->buf + p->tail, src, first);
    memcpy(p->buf, src + first, n - first);
    p->tail = n >= p->size - p->tail ? n - (p->size - p->tail) : p->tail + n;    /* also with a size of 0
         * 크기가 0일 때도 같다 */
    p->count += n;
    return n;
}

static uint32_t pipe_take(kw_pipe_t *p, uint8_t *dst, uint32_t len)
{
    uint32_t n = p->count < len ? p->count : len, first;
    first = p->size - p->head;
    if (first > n)
        first = n;
    memcpy(dst, p->buf + p->head, first);
    memcpy(dst + first, p->buf, n - first);
    p->head = n >= p->size - p->head ? n - (p->size - p->head) : p->head + n;
    p->count -= n;
    return n;
}

int kw_pipe_write(kw_pipe_t *p, const void *data, uint32_t len, uint32_t timeout)
{
    const uint8_t *src = (const uint8_t *)data;
    uint32_t done = 0, skey;
    struct deadline dl;
    kw_key_t key;

    /* All of it fits and nobody is waiting to read: no kernel lock.
     * 전부 들어가고 읽기를 기다리는 스레드가 없으므로 커널 잠금이 필요 없다. */
    skey = kw_spin_lock(&p->lock);
    if (!kw_nwait(&p->nwait) && p->size - p->count >= len) {
        (void)pipe_put(p, src, len);
        kw_spin_unlock(&p->lock, skey);
        return (int)len;
    }
    kw_spin_unlock(&p->lock, skey);

    key = kw_lock();
    kw_slow_enter(&p->lock, &p->nwait);
    deadline_set(&dl, timeout);
    for (;;) {
        uint32_t n = pipe_put(p, src + done, len - done);
        if (n) {
            done += n;
            wake_all(&p->rq);
        }
        if (done == len || timeout == KW_NO_WAIT || kw_noblock(key) ||
            deadline_passed(&dl))
            break;
        kw_wait_prepare_abs(&p->wq, dl.timed, dl.at);
        (void)kw_wait_block(&key, &p->lock, &p->nwait);     /* still counted: no moment in / 여전히 대기자 수에 포함되므로 */
        kw_raw_lock(&p->lock);                              /* which the pipe could go / 그사이에 파이프가 사라질 틈이 없다 */
    }
    kw_slow_leave(&p->lock, &p->nwait);
    kw_unlock(key);
    if (done || !len)
        return (int)done;
    return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_ETIMEOUT;
}

int kw_pipe_read(kw_pipe_t *p, void *data, uint32_t len, uint32_t timeout)
{
    uint8_t *dst = (uint8_t *)data;
    uint32_t n = 0, skey;
    struct deadline dl;
    kw_key_t key;

    /* Data is there and no writer is blocked: no kernel lock.
     * 데이터가 있고 대기 중인 쓰기 스레드가 없어 커널 잠금이 필요 없다. */
    skey = kw_spin_lock(&p->lock);
    if (!kw_nwait(&p->nwait) && (p->count || !len)) {
        n = pipe_take(p, dst, len);
        kw_spin_unlock(&p->lock, skey);
        return (int)n;
    }
    kw_spin_unlock(&p->lock, skey);

    key = kw_lock();
    kw_slow_enter(&p->lock, &p->nwait);
    deadline_set(&dl, timeout);
    for (;;) {
        n = pipe_take(p, dst, len);
        if (n) {
            wake_all(&p->wq);
            break;
        }
        if (!len || timeout == KW_NO_WAIT || kw_noblock(key) ||
            deadline_passed(&dl))
            break;
        kw_wait_prepare_abs(&p->rq, dl.timed, dl.at);
        (void)kw_wait_block(&key, &p->lock, &p->nwait);     /* still counted: no moment in / 여전히 대기자 수에 포함되므로 */
        kw_raw_lock(&p->lock);                              /* which the pipe could go / 그사이에 파이프가 사라질 틈이 없다 */
    }
    kw_slow_leave(&p->lock, &p->nwait);
    kw_unlock(key);
    if (n || !len)
        return (int)n;
    return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_ETIMEOUT;
}

/* ---- mailbox -----------------------------------------------------------
 * 메일박스 */
void kw_mbox_init(kw_mbox_t *mb)
{
    kw_list_init(&mb->txq);
    kw_list_init(&mb->rxq);
}

/* Copy from the sender's message to the receiver's and report back.
 * 송신 메시지를 수신 메시지로 복사한 뒤 결과를 알린다. */
static void mbox_transfer(kw_mbox_msg_t *tx, kw_thread_t *sender,
                          kw_mbox_msg_t *rx)
{
    uint32_t n = tx->size < rx->size ? tx->size : rx->size;
    if (n)
        memcpy(rx->data, tx->data, n);
    rx->size = n;
    rx->info = tx->info;
    rx->peer = sender;
    tx->size = n;
}

int kw_mbox_put(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout)
{
    kw_key_t key;
    kw_thread_t *cur;
    kw_node_t *n;

    if (kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    for (n = mb->rxq.next; n != &mb->rxq; n = n->next) {
        kw_thread_t *r = KW_CONTAINER(n, kw_thread_t, node);
        kw_mbox_msg_t *rx = (kw_mbox_msg_t *)r->wait_data;
        if ((msg->peer && msg->peer != r) || (rx->peer && rx->peer != cur))
            continue;
        mbox_transfer(msg, cur, rx);
        kw_unblock(r, KW_OK);
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    cur->wait_data = msg;
    kw_wait_prepare(&mb->txq, timeout);
    return kw_wait_commit(key);
}

int kw_mbox_get(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout)
{
    kw_key_t key;
    kw_thread_t *cur;
    kw_node_t *n;

    if (kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    for (n = mb->txq.next; n != &mb->txq; n = n->next) {
        kw_thread_t *s = KW_CONTAINER(n, kw_thread_t, node);
        kw_mbox_msg_t *tx = (kw_mbox_msg_t *)s->wait_data;
        if ((tx->peer && tx->peer != cur) || (msg->peer && msg->peer != s))
            continue;
        mbox_transfer(tx, s, msg);
        kw_unblock(s, KW_OK);
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    cur->wait_data = msg;
    kw_wait_prepare(&mb->rxq, timeout);
    return kw_wait_commit(key);
}

/* ---- poll --------------------------------------------------------------
 * 폴링 */
void kw_poll_event_init(kw_poll_event_t *ev, uint8_t type, void *obj, uint32_t arg)
{
    kw_list_init(&ev->node);
    ev->type = type;
    ev->obj = obj;
    ev->arg = arg;
    ev->ready = 0;
}

static kw_list_t *poll_list(const kw_poll_event_t *ev)
{
    switch (ev->type) {
    case KW_POLL_SEM:    return &((kw_sem_t *)ev->obj)->pollq;
    case KW_POLL_MSGQ:   return &((kw_msgq_t *)ev->obj)->pollq;
    case KW_POLL_EVT:    return &((kw_evt_t *)ev->obj)->pollq;
    case KW_POLL_QUEUE:  return &((kw_queue_t *)ev->obj)->pollq;
    case KW_POLL_SIGNAL: return &((kw_poll_signal_t *)ev->obj)->pollq;
    }
    return NULL;
}

/* Waiter counter of the object behind an event (NULL: always slow path).
 * 이벤트에 연결된 객체의 대기자 수다. NULL이면 항상 느린 경로를 쓴다. */
static uint32_t *poll_nwait(const kw_poll_event_t *ev)
{
    switch (ev->type) {
    case KW_POLL_SEM:   return &((kw_sem_t *)ev->obj)->nwait;
    case KW_POLL_MSGQ:  return &((kw_msgq_t *)ev->obj)->nwait;
    case KW_POLL_EVT:   return &((kw_evt_t *)ev->obj)->nwait;
    case KW_POLL_QUEUE: return &((kw_queue_t *)ev->obj)->nwait;
    }
    return NULL;
}

/* Lock of the object behind an event (NULL: the kernel lock covers it).
 * 이벤트에 연결된 객체의 잠금이다. NULL이면 커널 잠금으로 보호한다. */
static kw_spinlock_t *poll_lock(const kw_poll_event_t *ev)
{
    switch (ev->type) {
    case KW_POLL_SEM:   return &((kw_sem_t *)ev->obj)->lock;
    case KW_POLL_MSGQ:  return &((kw_msgq_t *)ev->obj)->lock;
    case KW_POLL_EVT:   return &((kw_evt_t *)ev->obj)->lock;
    case KW_POLL_QUEUE: return &((kw_queue_t *)ev->obj)->lock;
    }
    return NULL;
}

/* Word-sized reads without the object lock: a hint. kw_poll() decides with
 * poll_cond_sync() after it has counted itself in.
 * 객체 잠금 없이 한 워드씩 읽은 값은 참고용이다. kw_poll()은 자신을 대기자 수에 포함한 뒤 poll_cond_sync()로 결정한다. */
static int poll_cond(const kw_poll_event_t *ev)
{
    switch (ev->type) {
    case KW_POLL_SEM:    return ((kw_sem_t *)ev->obj)->count != 0;
    case KW_POLL_MSGQ:   return ((kw_msgq_t *)ev->obj)->count != 0;
    case KW_POLL_EVT:    return (((kw_evt_t *)ev->obj)->bits & ev->arg) != 0;
    case KW_POLL_QUEUE:  return ((kw_queue_t *)ev->obj)->head != NULL;
    case KW_POLL_SIGNAL: return ((kw_poll_signal_t *)ev->obj)->signaled != 0;
    }
    return 0;
}

/* The look that decides whether kw_poll() sleeps: after nwait was raised,
 * under the object's own lock (kernel lock held: order kernel -> object).
 * A fast path that changes the object holds that lock from its nwait check
 * to its change, so one of the two always sees the other.
 * kw_poll()이 대기할지 결정하는 검사다. nwait를 올린 뒤 객체 잠금을 잡고 검사한다. 커널 잠금을 이미 잡았으므로 순서는 커널에서
 * 객체 순이다. 객체를 바꾸는 빠른 경로는 nwait를 확인할 때부터 변경할 때까지 이 잠금을 잡으므로 둘 중 하나는 항상 상대를
 * 감지한다. */
static int poll_cond_sync(const kw_poll_event_t *ev)
{
    kw_spinlock_t *l = poll_lock(ev);
    int r;

    if (l)
        kw_raw_lock(l);
    r = poll_cond(ev);
    if (l)
        kw_raw_unlock(l);
    return r;
}

void kw_poll_notify(kw_list_t *pollq)
{
    kw_node_t *n;
    for (n = pollq->next; n != pollq; n = n->next) {
        kw_poll_event_t *ev = KW_CONTAINER(n, kw_poll_event_t, node);
        kw_thread_t *t = ev->poller;
        /* A registered poller that is still blocked is blocked in kw_poll():
         * it unregisters before it can wait on anything else.
         * 등록된 폴링 스레드가 여전히 대기 중이라면 kw_poll() 안에 있다. 다른 대기를 시작하기 전에 폴링 등록을 해제하기
         * 때문이다. */
        if (poll_cond(ev) && t->state == KW_ST_BLOCKED)
            kw_unblock(t, KW_OK);
    }
}

static void poll_unregister(kw_thread_t *t)
{
    kw_poll_event_t *ev = (kw_poll_event_t *)t->poll_ev;
    uint32_t i;
    for (i = 0; i < t->poll_n; i++) {
        uint32_t *nw = poll_nwait(&ev[i]);
        kw_list_remove(&ev[i].node);
        if (nw)
            kw_nwait_dec(nw);
    }
    t->poll_ev = NULL;
    t->poll_n = 0;
}

void kw_poll_cancel(kw_thread_t *t)
{
    if (t->poll_n)
        poll_unregister(t);
}

int kw_poll(kw_poll_event_t *ev, uint32_t n, uint32_t timeout)
{
    struct deadline dl;
    kw_thread_t *cur;
    kw_key_t key;
    uint32_t i;

    if (!ev || !n)
        return KW_EINVAL;
    for (i = 0; i < n; i++)
        if (!poll_list(&ev[i]))
            return KW_EINVAL;
    key = kw_lock();
    deadline_set(&dl, timeout);
    for (;;) {
        int any = 0;
        for (i = 0; i < n; i++) {
            ev[i].ready = (uint8_t)poll_cond(&ev[i]);
            any |= ev[i].ready;
        }
        if (any) {
            kw_unlock(key);
            return KW_OK;
        }
        if (timeout == KW_NO_WAIT) {
            kw_unlock(key);
            return KW_EAGAIN;
        }
        if (kw_noblock(key)) {
            kw_unlock(key);
            return KW_EISR;
        }
        if (deadline_passed(&dl)) {
            kw_unlock(key);
            return KW_ETIMEOUT;
        }
        cur = kw_current();
        for (i = 0; i < n; i++) {
            ev[i].poller = cur;
            kw_list_insert_before(poll_list(&ev[i]), &ev[i].node);
            /* Objects are changed without the kernel lock while nobody
             * waits: count ourselves in, then look once more below.
             * 대기자가 없으면 커널 잠금 없이 객체가 바뀔 수 있으므로 자신을 대기자 수에 포함한 뒤 아래에서 한 번 더 확인한다. */
            if (poll_nwait(&ev[i]))
                kw_nwait_inc(poll_nwait(&ev[i]));
        }
        cur->poll_ev = ev;
        cur->poll_n = n;
        for (i = 0; i < n; i++)
            if (poll_cond_sync(&ev[i]))
                break;
        if (i < n) {            /* became ready while we were registering / 등록하는 동안 준비 상태가 됐다 */
            poll_unregister(cur);
            continue;
        }
        kw_wait_prepare_abs(NULL, dl.timed, dl.at);
        (void)kw_wait_commit(key);
        key = kw_lock();
        poll_unregister(cur);
    }
}

void kw_poll_signal_init(kw_poll_signal_t *s)
{
    kw_list_init(&s->pollq);
    s->signaled = 0;
    s->result = 0;
}

int kw_poll_signal_raise(kw_poll_signal_t *s, int result)
{
    kw_key_t key = kw_lock();
    s->result = result;
    s->signaled = 1;
    kw_poll_notify(&s->pollq);
    kw_unlock(key);
    return KW_OK;
}

void kw_poll_signal_reset(kw_poll_signal_t *s)
{
    kw_key_t key = kw_lock();
    s->signaled = 0;
    kw_unlock(key);
}

/* ---- ring buffer -------------------------------------------------------
 * 링 버퍼 */
/* head and tail are free-running counters; only the producer writes head
 * and only the consumer writes tail, so no lock is needed for one of each.
 * head와 tail은 계속 증가하는 카운터다. head는 생산자만, tail은 소비자만 쓰므로 각각 하나씩이면 잠금이 필요 없다. */
int kw_ring_init(kw_ring_t *r, void *buf, uint32_t size)
{
    if (!r || !buf || !size || (size & (size - 1)))
        return KW_EINVAL;
    r->buf = (uint8_t *)buf;
    r->size = size;
    r->head = r->tail = 0;
    return KW_OK;
}

uint32_t kw_ring_used(const kw_ring_t *r)
{
    uint32_t tail = kw_atomic_get_relaxed(&r->tail), used;

    kw_smp_mb();                /* the tail first: no head that is read later lies behind it
                                 * tail부터 읽는다. 나중에 읽은 head는 그보다 뒤처질 수 없다. */
    used = kw_atomic_get_relaxed(&r->head) - tail;
    return used < r->size ? used : r->size;     /* more: both sides went on between the two reads
                                                 * 더 크면 두 번 읽는 사이에 양쪽 모두 진행했다 */
}

uint32_t kw_ring_put(kw_ring_t *r, const void *data, uint32_t len)
{
    uint32_t head = r->head;
    uint32_t space = r->size - (head - kw_atomic_get_relaxed(&r->tail));
    uint32_t off = head & (r->size - 1), first;

    kw_smp_mb();                /* the index before the space it has freed / 반환한 공간에 접근하기 전에 인덱스를 읽는다 */
    if (len > space)
        len = space;
    first = r->size - off;
    if (first > len)
        first = len;
    memcpy(r->buf + off, data, first);
    memcpy(r->buf, (const uint8_t *)data + first, len - first);
    kw_smp_mb();                /* the data before the index / 인덱스보다 데이터를 먼저 쓴다 */
    kw_arch_store(&r->head, head + len);
    return len;
}

uint32_t kw_ring_get(kw_ring_t *r, void *data, uint32_t len)
{
    uint32_t tail = r->tail;
    uint32_t used = kw_atomic_get_relaxed(&r->head) - tail;
    uint32_t off = tail & (r->size - 1), first;

    kw_smp_mb();                /* the index before the data behind it / 해당 위치의 데이터보다 인덱스를 먼저 읽는다 */
    if (len > used)
        len = used;
    first = r->size - off;
    if (first > len)
        first = len;
    memcpy(data, r->buf + off, first);
    memcpy((uint8_t *)data + first, r->buf, len - first);
    kw_smp_mb();                /* the data has been read before the space is free / 공간을 비우기 전에 데이터를 다 읽었다 */
    kw_arch_store(&r->tail, tail + len);
    return len;
}

const void *kw_ring_span(const kw_ring_t *r, uint32_t *len)
{
    uint32_t tail = r->tail;
    uint32_t used = kw_atomic_get_relaxed(&r->head) - tail;
    uint32_t off = tail & (r->size - 1), first = r->size - off;

    kw_smp_mb();                /* the index before the data behind it / 해당 위치의 데이터보다 인덱스를 먼저 읽는다 */
    *len = used < first ? used : first;
    return r->buf + off;
}

uint32_t kw_ring_skip(kw_ring_t *r, uint32_t len)
{
    uint32_t tail = r->tail;
    uint32_t used = kw_atomic_get_relaxed(&r->head) - tail;

    if (len > used)
        len = used;
    kw_smp_mb();                /* the data has been read before the space is free / 공간을 비우기 전에 데이터를 다 읽었다 */
    kw_arch_store(&r->tail, tail + len);
    return len;
}

/* ---- exports for loadable modules ------------------------------------------------------------------
 * 동적 모듈용 내보내기 항목 */
#include <kw/kw_export.h>
KW_EXPORT_HEADER(ipc, "kw/kw.h");
KW_EXPORT_RULE(ipc, "const KW_CFG_TICK_HZ KW_NO_WAIT KW_FOREVER KW_HEAP_ALL KW_POLL_SEM KW_POLL_MSGQ KW_POLL_EVT KW_POLL_QUEUE KW_POLL_SIGNAL");
KW_EXPORT_RULE(ipc, "const KW_ETIMEOUT KW_EAGAIN KW_EINVAL KW_EISR KW_EPERM KW_ENOMEM KW_EBUSY KW_EEXIST");
KW_EXPORT(ipc, kw_queue_init);
KW_EXPORT(ipc, kw_queue_append);
KW_EXPORT(ipc, kw_queue_prepend);
KW_EXPORT(ipc, kw_queue_get);
KW_EXPORT(ipc, kw_queue_peek);
KW_EXPORT(ipc, kw_queue_remove);
KW_EXPORT(ipc, kw_queue_is_empty);
KW_EXPORT(ipc, kw_pipe_init);
KW_EXPORT(ipc, kw_pipe_write);
KW_EXPORT(ipc, kw_pipe_read);
