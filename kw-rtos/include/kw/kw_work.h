/* kw-rtos work queues: defer work from an ISR (or any context) to a thread. */
#ifndef KW_WORK_H
#define KW_WORK_H

#include "kw/kw.h"

#ifdef __cplusplus
extern "C" {
#endif

struct kw_work;
typedef void (*kw_work_fn)(struct kw_work *work);

/* Embed in your own struct to pass context (use offsetof to get back). */
typedef struct kw_work {
    void *link;                 /* queue link: must stay first */
    kw_work_fn fn;
    uint32_t pending;           /* queued and not yet started */
} kw_work_t;

typedef struct kw_workq {
    kw_thread_t thread;
    kw_queue_t queue;
} kw_workq_t;

typedef struct kw_dwork {
    kw_work_t work;
    kw_timer_t timer;
    kw_workq_t *wq;
} kw_dwork_t;

int kw_workq_start(kw_workq_t *wq, const char *name, void *stack,
                   uint32_t stack_size, uint8_t prio, uint32_t affinity);
void kw_work_init(kw_work_t *w, kw_work_fn fn);
/* Queue the work. Returns 1 if queued, 0 if it was already pending (it then
 * runs once). ISR-safe. A handler may resubmit its own work. */
int kw_work_submit(kw_workq_t *wq, kw_work_t *w);
/* Remove a pending work. Returns 1 if it was removed before running. */
int kw_work_cancel(kw_workq_t *wq, kw_work_t *w);
/* Wait until everything queued before this call has run. Threads only. */
int kw_workq_flush(kw_workq_t *wq, uint32_t timeout);

void kw_dwork_init(kw_dwork_t *dw, kw_work_fn fn);
/* Queue the work after `delay` ticks (restarts the delay if already
 * scheduled). ISR-safe. */
int kw_dwork_schedule(kw_workq_t *wq, kw_dwork_t *dw, uint32_t delay);
int kw_dwork_cancel(kw_dwork_t *dw);

/* System work queue: one shared worker thread. Start it once after
 * kw_kernel_init(); stack size and priority come from kw_config.h. */
extern kw_workq_t kw_sys_workq;
int kw_sys_workq_start(void);

#ifdef __cplusplus
}
#endif
#endif /* KW_WORK_H */
