/* kw-rtos work queues. */
#include "kw_internal.h"
#include "kw/kw_work.h"

#if KW_CFG_SYS_WORKQ_PRIO == 255        /* "one above the lowest", whatever the number of levels is */
#define SYS_WORKQ_PRIO (KW_PRIO_LOWEST - 1)
#else
#define SYS_WORKQ_PRIO KW_CFG_SYS_WORKQ_PRIO
#endif

kw_workq_t kw_sys_workq;
static uint32_t sys_stack[KW_CFG_SYS_WORKQ_STACK_SIZE / sizeof(uint32_t)];

static void workq_main(void *arg)
{
    kw_workq_t *wq = (kw_workq_t *)arg;
    for (;;) {
        kw_work_t *w = (kw_work_t *)kw_queue_get(&wq->queue, KW_FOREVER);
        if (!w)
            continue;
        /* Cleared before the handler runs, so the handler (or anyone) can
         * submit the same work again. The barrier: a submission that still
         * finds it set returns 0 and relies on this run, so the handler must
         * not read anything before the clearing store is visible. */
        kw_atomic_release(&w->pending);
        kw_smp_mb();
        w->fn(w);
    }
}

int kw_workq_start(kw_workq_t *wq, const char *name, void *stack,
                   uint32_t stack_size, uint8_t prio, uint32_t affinity)
{
    kw_queue_init(&wq->queue);
    return kw_thread_create(&wq->thread, name, workq_main, wq, stack,
                            stack_size, prio, affinity);
}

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
    kw_queue_append(&wq->queue, w);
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

static void dwork_expired(void *arg)
{
    kw_dwork_t *dw = (kw_dwork_t *)arg;
    (void)kw_work_submit(dw->wq, &dw->work);
}

void kw_dwork_init(kw_dwork_t *dw, kw_work_fn fn)
{
    kw_work_init(&dw->work, fn);
    kw_timer_init(&dw->timer, dwork_expired, dw);
    dw->wq = NULL;
}

int kw_dwork_schedule(kw_workq_t *wq, kw_dwork_t *dw, uint32_t delay)
{
    dw->wq = wq;
    if (delay == 0)
        return kw_work_submit(wq, &dw->work);
    return kw_timer_start(&dw->timer, delay, 0);
}

int kw_dwork_cancel(kw_dwork_t *dw)
{
    (void)kw_timer_stop(&dw->timer);
    return dw->wq ? kw_work_cancel(dw->wq, &dw->work) : 0;
}
