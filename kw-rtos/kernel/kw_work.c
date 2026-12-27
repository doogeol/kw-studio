/* kw-rtos work queues.
 * kw-rtos 작업 큐다. */
#include "kw_internal.h"
#include <kw/kw_work.h>

#if KW_CFG_SYS_WORKQ_PRIO == 255        /* "one above the lowest", whatever the number of levels is
                                         * 우선순위 단계 수와 관계없이 가장 낮은 단계보다 한 단계 높다 */
#define SYS_WORKQ_PRIO (KW_PRIO_LOWEST - 1)
#else
#define SYS_WORKQ_PRIO KW_CFG_SYS_WORKQ_PRIO
#endif

kw_workq_t kw_sys_workq;
static uint32_t sys_stack[KW_CFG_SYS_WORKQ_STACK_SIZE / sizeof(uint32_t)] __attribute__((aligned(KW_ARCH_STACK_BASE_ALIGN)));

static void workq_main(void *arg)
{
    kw_workq_t *wq = (kw_workq_t *)arg;
    for (;;) {
        kw_work_t *w = (kw_work_t *)kw_queue_get(&wq->queue, KW_FOREVER);
        kw_work_fn fn;
        if (!w)                         /* woken by kw_queue_append_keep(): the item is in the queue
                                         * kw_queue_append_keep()으로 깨어났으므로 항목이 큐에 있다 */
            continue;
        fn = w->fn;
#if KW_CFG_MODULES
        wq->item = w;
        kw_smp_mb();                    /* who sees this `running` sees this item or a later one
                                         * 이 `running`을 읽는 쪽은 이 항목 또는 그 이후 항목을 본다 */
        wq->running = fn;
#endif
        /* Cleared before the handler runs, so the handler (or anyone) can
         * submit the same work again. The barrier: a submission that still
         * finds it set returns 0 and relies on this run, so the handler must
         * not read anything before the clearing store is visible.
         * 핸들러 자신이나 다른 쪽이 같은 작업을 다시 제출할 수 있도록 실행 전에 지운다. 아직 설정된 상태를 본 제출 호출은 0을
         * 반환하고 이번 실행에 기대므로 지운 값이 보이기 전에 핸들러가 아무것도 읽지 못하도록 장벽을 둔다. */
        kw_atomic_release(&w->pending);
        kw_smp_mb();
        fn(w);
#if KW_CFG_MODULES
        kw_smp_mb();                    /* what the handler did is visible before it counts as done
                                         * 완료로 간주하기 전에 핸들러가 처리한 내용이 보인다 */
        wq->running = NULL;
#endif
    }
}

int kw_workq_start(kw_workq_t *wq, const char *name, void *stack,
                   uint32_t stack_size, uint8_t prio, uint32_t affinity)
{
    kw_queue_init(&wq->queue);
#if KW_CFG_MODULES
    wq->running = NULL;
#endif
    return kw_thread_create(&wq->thread, name, workq_main, wq, stack,
                            stack_size, prio, affinity);
}

#if KW_CFG_MODULES
/* A work queue exists as long as its worker thread does: it is found through the thread, there is no second list.
 * 작업 큐는 작업 스레드가 있는 동안 존재한다. 스레드를 통해 찾으므로 별도 목록이 없다. */
int kw_work_purge_range(uintptr_t lo, uintptr_t hi)
{
    kw_key_t key = kw_lock();
    kw_node_t *node;
    int n = 0, busy = 0;

    for (node = kw_all_threads.next; node != &kw_all_threads; node = node->next) {
        kw_workq_t *wq = KW_CONTAINER(KW_CONTAINER(node, kw_thread_t, all_node), kw_workq_t, thread);
        kw_work_t *w;
        kw_work_fn fn;

        if (wq->thread.entry != workq_main)
            continue;
        do {                            /* a queue of the range loses every item, others only its items
                                         * 범위 안의 큐에서는 모든 항목을, 다른 큐에서는 범위 안의 항목만 뺀다 */
            kw_raw_lock(&wq->queue.lock);
            for (w = (kw_work_t *)wq->queue.head; w; w = (kw_work_t *)w->link)
                if (KW_IN_RANGE(wq) || KW_IN_RANGE(w) || KW_IN_RANGE(w->fn))
                    break;
            if (w) {                    /* all of it under this lock: behind it the item may be something else
                                         * 이 잠금 안에서 모두 처리한다. 잠금을 풀면 해당 항목이 다른 용도로 쓰일 수 있다. */
                (void)kw_queue_remove_locked(&wq->queue, w);
                kw_atomic_release(&w->pending);
                n++;
            }
            kw_raw_unlock(&wq->queue.lock);
        } while (w);
        /* The worker waits for work, runs a handler, or is between the two: then it may have an item of the
         * range in its hands.
         * 작업 스레드는 작업을 기다리거나 핸들러를 실행하거나 그 중간에 있다. 중간이라면 범위 안의 항목을 들고 있을 수 있다. */
        fn = wq->running;
        kw_smp_mb();
        if (fn ? KW_IN_RANGE(fn) || KW_IN_RANGE(wq->item) : wq->thread.waitq != &wq->queue.waitq)
            busy = 1;
    }
    kw_unlock(key);
    return busy ? -1 : n;
}
#endif

int kw_sys_workq_start(void)
{
    return kw_workq_start(&kw_sys_workq, "sysworkq", sys_stack,
                          sizeof(sys_stack), SYS_WORKQ_PRIO,
                          KW_AFFINITY_ANY);
}

void kw_work_init(kw_work_t *w, kw_work_fn fn)
{
    w->link = NULL;
    w->fn = fn;
    w->pending = 0;
}

int kw_work_submit(kw_workq_t *wq, kw_work_t *w)
{
    if (kw_atomic_tas(&w->pending))
        return 0;
    kw_queue_append_keep(&wq->queue, w);    /* kw_work_cancel() finds it until the worker runs and takes it
                                             * 작업 스레드가 실행돼 가져갈 때까지 kw_work_cancel()이 항목을 찾을 수 있다 */
    return 1;
}

int kw_work_cancel(kw_workq_t *wq, kw_work_t *w)
{
    if (kw_queue_remove(&wq->queue, w) != KW_OK)
        return 0;
    kw_atomic_release(&w->pending);
    return 1;
}

struct flush_work {
    kw_work_t work;
    kw_sem_t done;
};

static void flush_fn(kw_work_t *w)
{
    kw_sem_give(&((struct flush_work *)w)->done);
}

int kw_workq_flush(kw_workq_t *wq, uint32_t timeout)
{
    struct flush_work f;
    kw_key_t key = kw_arch_irq_save();
    int r = kw_noblock(key) ? KW_EISR : KW_OK;

    kw_arch_irq_restore(key);
    if (r != KW_OK)
        return r;                       /* before anything points into this frame
                                         * 이 스택 프레임을 가리키는 포인터가 생기기 전에 처리한다 */
    kw_work_init(&f.work, flush_fn);
    kw_sem_init(&f.done, 0, 1);
    kw_work_submit(wq, &f.work);
    r = kw_sem_take(&f.done, timeout);
    if (r != KW_OK && !kw_work_cancel(wq, &f.work))
        (void)kw_sem_take(&f.done, KW_FOREVER);     /* it is running: let it finish / 실행 중이므로 끝까지 실행하게 둔다 */
    return r;
}

/* Kernel lock held from the end of the delay until the work is queued: kw_dwork_cancel() finds one of the two, never the
 * moment between them, and nothing touches *dw after it.
 * 지연이 끝날 때부터 작업이 큐에 들어갈 때까지 커널 잠금을 잡고 있다. kw_dwork_cancel()은 둘 중 하나만 보며 그 중간 상태는 볼
 * 수 없다. 그 뒤에는 아무도 *dw에 접근하지 않는다. */
static void dwork_expired(void *arg)
{
    kw_dwork_t *dw = (kw_dwork_t *)arg;
    if (!kw_atomic_tas(&dw->work.pending))
        kw_queue_append_keep_locked(&dw->wq->queue, &dw->work);
}

void kw_dwork_init(kw_dwork_t *dw, kw_work_fn fn)
{
    kw_work_init(&dw->work, fn);
    kw_timer_init(&dw->timer, dwork_expired, dw);
    dw->timer.to.kind = KW_TO_TIMER_LOCKED;
    dw->wq = NULL;
}

int kw_dwork_schedule(kw_workq_t *wq, kw_dwork_t *dw, uint32_t delay)
{
    dw->wq = wq;
    if (delay == 0) {
        (void)kw_timer_stop(&dw->timer);        /* a delay that still runs would submit it once more
                                                 * 지연이 아직 진행 중이면 한 번 더 제출하게 된다 */
        return kw_work_submit(wq, &dw->work);
    }
    return kw_timer_start(&dw->timer, delay, 0);
}

int kw_dwork_cancel(kw_dwork_t *dw)
{
    kw_key_t key = kw_lock();
    int stopped = kw_timer_stop_locked(&dw->timer);

    kw_unlock(key);
    if (dw->wq && kw_work_cancel(dw->wq, &dw->work))    /* both: scheduled again while it waited in the queue
                                                         * 둘 다 해당하면 큐에서 기다리는 동안 다시 예약된 것이다 */
        stopped = 1;
    return stopped != 0;
}
