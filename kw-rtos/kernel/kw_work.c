/* kw-rtos work queues. */
#include "kw_internal.h"
#include <kw/kw_work.h>

#if KW_CFG_SYS_WORKQ_PRIO == 255        /* "one above the lowest", whatever the number of levels is */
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
        if (!w)                         /* woken by kw_queue_append_keep(): the item is in the queue */
            continue;
        fn = w->fn;
#if KW_CFG_MODULES
        wq->item = w;
        kw_smp_mb();                    /* who sees this `running` sees this item or a later one */
        wq->running = fn;
#endif
        /* Cleared before the handler runs, so the handler (or anyone) can
         * submit the same work again. The barrier: a submission that still
         * finds it set returns 0 and relies on this run, so the handler must
         * not read anything before the clearing store is visible. */
        kw_atomic_release(&w->pending);
        kw_smp_mb();
        fn(w);
#if KW_CFG_MODULES
        kw_smp_mb();                    /* what the handler did is visible before it counts as done */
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
/* A work queue exists as long as its worker thread does: it is found through the thread, there is no second list. */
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
        do {                            /* a queue of the range loses every item, others only its items */
            kw_raw_lock(&wq->queue.lock);
            for (w = (kw_work_t *)wq->queue.head; w; w = (kw_work_t *)w->link)
                if (KW_IN_RANGE(wq) || KW_IN_RANGE(w) || KW_IN_RANGE(w->fn))
                    break;
            if (w) {                    /* all of it under this lock: behind it the item may be something else */
                (void)kw_queue_remove_locked(&wq->queue, w);
                kw_atomic_release(&w->pending);
                n++;
            }
            kw_raw_unlock(&wq->queue.lock);
        } while (w);
        /* The worker waits for work, runs a handler, or is between the two: then it may have an item of the
         * range in its hands. */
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
    kw_queue_append_keep(&wq->queue, w);    /* kw_work_cancel() finds it until the worker runs and takes it */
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
        return r;                       /* before anything points into this frame */
    kw_work_init(&f.work, flush_fn);
    kw_sem_init(&f.done, 0, 1);
    kw_work_submit(wq, &f.work);
    r = kw_sem_take(&f.done, timeout);
    if (r != KW_OK && !kw_work_cancel(wq, &f.work))
        (void)kw_sem_take(&f.done, KW_FOREVER);     /* it is running: let it finish */
    return r;
}

/* Kernel lock held from the end of the delay until the work is queued: kw_dwork_cancel() finds one of the two, never the
 * moment between them, and nothing touches *dw after it. */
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
        (void)kw_timer_stop(&dw->timer);        /* a delay that still runs would submit it once more */
        return kw_work_submit(wq, &dw->work);
    }
    return kw_timer_start(&dw->timer, delay, 0);
}

int kw_dwork_cancel(kw_dwork_t *dw)
{
    kw_key_t key = kw_lock();
    int stopped = kw_timer_stop_locked(&dw->timer);

    kw_unlock(key);
    if (dw->wq && kw_work_cancel(dw->wq, &dw->work))    /* both: scheduled again while it waited in the queue */
        stopped = 1;
    return stopped != 0;
}
