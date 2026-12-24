/* kw-rtos work queues: defer work from an ISR (or any context) to a thread.
 * The names of the contexts (thread, interrupt, boot, any) are those of kw/kw.h. */
#ifndef KW_WORK_H
#define KW_WORK_H

#include "kw/kw.h"

#ifdef __cplusplus
extern "C" {
#endif

struct kw_work;
/* A handler. It runs in the thread of the queue and may block, but then holds up the work behind it. The kernel does
 * not touch *work after the call: the handler may free it. */
typedef void (*kw_work_fn)(struct kw_work *work);

/* Embed in your own struct to pass context (use offsetof to get back). */
typedef struct kw_work {
    void *link;                 /* queue link: must stay first */
    kw_work_fn fn;
    uint32_t pending;           /* queued and not yet started */
} kw_work_t;

/* A queue with its worker thread. Kernel use. */
typedef struct kw_workq {
    kw_thread_t thread;
    kw_queue_t queue;
} kw_workq_t;

/* Work with a delay. The handler gets a pointer to `work`, the first member. */
typedef struct kw_dwork {
    kw_work_t work;
    kw_timer_t timer;
    kw_workq_t *wq;
} kw_dwork_t;

/* Start a queue. The arguments are those of kw_thread_create() for its worker thread. KW_OK or KW_EINVAL. Any
 * context. */
int kw_workq_start(kw_workq_t *wq, const char *name, void *stack,
                   uint32_t stack_size, uint8_t prio, uint32_t affinity);
/* Prepare a work item, while it is in no queue. Any context. */
void kw_work_init(kw_work_t *w, kw_work_fn fn);
/* Queue the work. Returns 1 if queued, 0 if it was already pending (it then
 * runs once). A handler may resubmit its own work. Any context. */
int kw_work_submit(kw_workq_t *wq, kw_work_t *w);
/* Remove a pending work from its queue. Returns 1 if it was removed before
 * running, 0 if it is not queued: it may be running now. Any context. */
int kw_work_cancel(kw_workq_t *wq, kw_work_t *w);
/* Wait until everything queued before this call has run. KW_OK, KW_ETIMEOUT,
 * KW_EAGAIN with KW_NO_WAIT, KW_EISR where blocking is not allowed. After the
 * time is up it still waits for the handler that is running. Thread context, but
 * not from a handler of the same queue. */
int kw_workq_flush(kw_workq_t *wq, uint32_t timeout);

/* Prepare delayed work, while it is not scheduled. Any context. */
void kw_dwork_init(kw_dwork_t *dw, kw_work_fn fn);
/* Queue the work after `delay` ticks (restarts the delay if already
 * scheduled). 0: at once, with the result of kw_work_submit(); else KW_OK. Any
 * context. */
int kw_dwork_schedule(kw_workq_t *wq, kw_dwork_t *dw, uint32_t delay);
/* Stop the delay and take the work out of its queue. Returns 1 if it was
 * waiting in the queue, else 0. Any context. */
int kw_dwork_cancel(kw_dwork_t *dw);

/* System work queue: one shared worker thread. Start it once after
 * kw_kernel_init(); stack size and priority come from kw_config.h. KW_OK or
 * KW_EINVAL. Any context. */
extern kw_workq_t kw_sys_workq;
int kw_sys_workq_start(void);

#ifdef __cplusplus
}
#endif
#endif /* KW_WORK_H */
