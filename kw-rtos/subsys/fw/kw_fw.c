/* kw-rtos event framework. Built only on the public kernel API.
 * kw-rtos 이벤트 프레임워크다. 공개 커널 API만으로 구현했다. */
#include <kw/kw_fw.h>
#include <kw/kw_atomic.h>

static kw_pool_t pools[KW_CFG_FW_MAX_POOLS];
static uint32_t npools;
static kw_actor_t *actors[KW_CFG_FW_MAX_ACTORS];
static kw_atomic_t nactors;
static kw_atomic_t subscribers[KW_CFG_FW_MAX_SIG];

static const kw_event_t entry_evt = { KW_SIG_ENTRY, 0, 0 };
static const kw_event_t exit_evt = { KW_SIG_EXIT, 0, 0 };

void kw_fw_init(void)
{
    uint32_t i;
    npools = 0;
    nactors = 0;
    for (i = 0; i < KW_CFG_FW_MAX_SIG; i++)
        subscribers[i] = 0;
}

/* ---- events ------------------------------------------------------------
 * 이벤트 */
int kw_fw_pool_add(void *mem, uint32_t blk_size, uint32_t nblk)
{
    int r;
    if (npools >= KW_CFG_FW_MAX_POOLS)
        return KW_ENOMEM;
    if (npools && pools[npools - 1].blk >= blk_size)
        return KW_EINVAL;       /* must be added in ascending size order / 크기가 작은 순서부터 추가해야 한다 */
    r = kw_pool_init(&pools[npools], mem, blk_size, nblk);
    if (r == KW_OK)
        npools++;
    return r;
}

kw_event_t *kw_event_new(uint32_t size, uint16_t sig)
{
    uint32_t i;
    for (i = 0; i < npools; i++) {
        if (pools[i].blk >= size) {
            kw_event_t *e = (kw_event_t *)kw_pool_alloc(&pools[i]);
            if (e) {
                e->sig = sig;
                e->pool = (uint8_t)(i + 1);
                e->ref = 0;
                return e;
            }
        }
    }
    return NULL;
}

/* The reference count is one byte: it changes under the lock of the pool
 * the event came from, so no 8-bit atomic operation is needed.
 * 참조 횟수는 한 바이트다. 이벤트를 가져온 풀의 잠금을 잡고 변경하므로 8비트 원자 연산이 필요 없다. */
static void event_ref(const kw_event_t *e)
{
    kw_event_t *m = (kw_event_t *)(uintptr_t)e;
    if (m->pool) {
        kw_pool_t *p = &pools[m->pool - 1];
        uint32_t key = kw_spin_lock(&p->lock);
        m->ref++;
        kw_spin_unlock(&p->lock, key);
    }
}

void kw_event_gc(const kw_event_t *e)
{
    kw_event_t *m = (kw_event_t *)(uintptr_t)e;
    kw_pool_t *p;
    uint32_t key;
    int last;

    if (!m || !m->pool)
        return;
    p = &pools[m->pool - 1];
    key = kw_spin_lock(&p->lock);
    last = m->ref == 0 || --m->ref == 0;    /* 0: never posted, the caller is the only holder
                                             * 0이면 아직 게시하지 않아 호출자만 보유 중이다 */
    kw_spin_unlock(&p->lock, key);
    if (last)
        kw_pool_free(p, m);
}

/* ---- actors ------------------------------------------------------------
 * 액터 */
static void actor_dispatch(kw_actor_t *a, const kw_event_t *e)
{
    int r = a->state(a, e);
    while (r == KW_TRANSITION) {
        kw_state_t target = a->next;
        (void)a->state(a, &exit_evt);
        a->state = target;
        r = a->state(a, &entry_evt);
    }
}

static void actor_main(void *arg)
{
    kw_actor_t *a = (kw_actor_t *)arg;
    const kw_event_t *e;

    actor_dispatch(a, &entry_evt);
    for (;;) {
        if (kw_msgq_recv(&a->queue, &e, KW_FOREVER) != KW_OK)
            continue;
        actor_dispatch(a, e);
        kw_event_gc(e);
    }
}

int kw_actor_start(kw_actor_t *a, const char *name, uint8_t prio,
                   uint32_t affinity, void *stack, uint32_t stack_size,
                   const kw_event_t **qbuf, uint32_t qlen, kw_state_t initial)
{
    uint32_t id;

    if (!a || !initial || kw_msgq_init(&a->queue, qbuf, sizeof(qbuf[0]), qlen) != KW_OK)
        return KW_EINVAL;
    id = kw_atomic_add(&nactors, 1u);
    if (id >= KW_CFG_FW_MAX_ACTORS)
        return KW_ENOMEM;
    actors[id] = a;

    a->id = (uint8_t)id;
    a->state = initial;
    a->next = initial;
    return kw_thread_create(&a->thread, name, actor_main, a, stack, stack_size,
                            prio, affinity);
}

int kw_actor_post(kw_actor_t *a, const kw_event_t *e)
{
    event_ref(e);
    if (kw_msgq_send(&a->queue, &e, KW_NO_WAIT) != KW_OK) {
        kw_event_gc(e);
        return KW_EAGAIN;
    }
    return KW_OK;
}

/* ---- publish / subscribe -----------------------------------------------
 * 발행과 구독 */
int kw_subscribe(kw_actor_t *a, uint16_t sig)
{
    if (sig >= KW_CFG_FW_MAX_SIG)
        return KW_EINVAL;
    (void)kw_atomic_or(&subscribers[sig], 1u << a->id);
    return KW_OK;
}

int kw_unsubscribe(kw_actor_t *a, uint16_t sig)
{
    if (sig >= KW_CFG_FW_MAX_SIG)
        return KW_EINVAL;
    (void)kw_atomic_and(&subscribers[sig], ~(1u << a->id));
    return KW_OK;
}

int kw_publish(const kw_event_t *e)
{
    uint32_t mask;
    int dropped = 0;

    if (e->sig >= KW_CFG_FW_MAX_SIG) {
        kw_event_gc(e);
        return KW_EINVAL;
    }
    event_ref(e);               /* keep it alive while fanning out / 여러 곳에 전달하는 동안 살아 있게 한다 */
    mask = kw_atomic_get(&subscribers[e->sig]);
    while (mask) {
        uint32_t id = (uint32_t)__builtin_ctz(mask);
        mask &= mask - 1;
        if (kw_actor_post(actors[id], e) != KW_OK)
            dropped++;
    }
    kw_event_gc(e);
    return dropped;
}

/* ---- time events -------------------------------------------------------
 * 시간 이벤트 */
static void tevent_fire(void *arg)
{
    kw_tevent_t *te = (kw_tevent_t *)arg;
    (void)kw_actor_post(te->target, &te->evt);
}

void kw_tevent_init(kw_tevent_t *te, kw_actor_t *target, uint16_t sig)
{
    te->target = target;
    te->evt.sig = sig;
    te->evt.pool = 0;
    te->evt.ref = 0;
    kw_timer_init(&te->timer, tevent_fire, te);
}
