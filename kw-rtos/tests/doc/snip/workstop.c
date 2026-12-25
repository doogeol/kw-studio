/* doc/kernel/work.md: what cancel and flush say, and how a driver stops its work. */
#include <stddef.h>
#include "doc_snip.h"
#include <kw/kw_atomic.h>
#include <kw/kw_work.h>

static kw_workq_t queue;
static uint32_t queue_stack[256] __attribute__((aligned(8)));
static kw_sem_t entered, gate;

/* doc:begin handlers */
static kw_work_t slow, quick;
static uint32_t slow_runs, quick_runs;

static void slow_handler(kw_work_t *w)
{
    (void)w;
    slow_runs++;
    (void)kw_sem_give(&entered);
    (void)kw_sem_take(&gate, KW_FOREVER);           /* the example decides when it ends */
}

static void quick_handler(kw_work_t *w) { (void)w; quick_runs++; }
/* doc:end handlers */

static void results(void)
{
    /* doc:begin results */
    (void)kw_work_submit(&queue, &slow);
    (void)kw_sem_take(&entered, KW_FOREVER);        /* from here on slow_handler() is running */
    (void)kw_work_submit(&queue, &quick);           /* waits behind it */

    doc_print("submit quick again: %d\n", kw_work_submit(&queue, &quick));      /* 0: it is queued, one run is enough */
    doc_print("cancel quick: %d\n", kw_work_cancel(&queue, &quick));            /* 1: it will not run */
    doc_print("cancel slow: %d\n", kw_work_cancel(&queue, &slow));              /* 0: too late, it runs */
    doc_print("submit slow: %d\n", kw_work_submit(&queue, &slow));              /* 1: once more after this run */
    doc_print("flush without waiting: %d\n", kw_workq_flush(&queue, KW_NO_WAIT));                /* KW_EAGAIN: not empty */
    /* doc:end results */
}

/* doc:begin stop */
struct sensor {
    kw_work_t read;                                 /* submitted by the interrupt handler */
    kw_dwork_t retry;                               /* submitted by its timer */
    kw_atomic_t stopping;
    uint32_t reads;
};
static struct sensor sensor;

static void sensor_read(struct sensor *s)
{
    if (kw_atomic_get(&s->stopping) == 0u)          /* a late run finds the flag and leaves the device alone */
        s->reads++;
}

static void read_handler(kw_work_t *w)  { sensor_read((struct sensor *)((char *)w - offsetof(struct sensor, read))); }
static void retry_handler(kw_work_t *w) { sensor_read((struct sensor *)((char *)w - offsetof(struct sensor, retry))); }

static void sensor_stop(struct sensor *s)           /* thread context, but not a handler of this queue */
{
    /* first of all the driver masks its interrupt line: nobody submits `read` any more */
    kw_atomic_set(&s->stopping, 1);
    (void)kw_dwork_cancel(&s->retry);
    (void)kw_work_cancel(&queue, &s->read);
    (void)kw_workq_flush(&queue, KW_FOREVER);       /* the handler that is running now has returned */
}
/* doc:end stop */

void doc_main(void)
{
    kw_sem_init(&entered, 0, 1);
    kw_sem_init(&gate, 0, 1);
    kw_work_init(&slow, slow_handler);
    kw_work_init(&quick, quick_handler);
    (void)kw_workq_start(&queue, "queue", queue_stack, sizeof queue_stack, 2, KW_AFFINITY_ANY);
    results();
    /* doc:begin drain */
    (void)kw_sem_give(&gate);                       /* the first run ends, the second one begins */
    (void)kw_sem_take(&entered, KW_FOREVER);
    (void)kw_sem_give(&gate);
    (void)kw_workq_flush(&queue, KW_FOREVER);       /* everything that was queued before this call has run */
    doc_print("slow ran %u times, quick %u times\n", slow_runs, quick_runs);
    /* doc:end drain */

    /* doc:begin delayed */
    kw_work_init(&sensor.read, read_handler);
    kw_dwork_init(&sensor.retry, retry_handler);
    (void)kw_dwork_schedule(&queue, &sensor.retry, KW_MS(20));
    doc_print("cancel retry: %d\n", kw_dwork_cancel(&sensor.retry));    /* 1: the delay was still running */
    (void)kw_thread_sleep(KW_MS(40));
    doc_print("reads: %u\n", sensor.reads);                             /* and still it does not come */
    /* doc:end delayed */
    (void)kw_work_submit(&queue, &sensor.read);
    sensor_stop(&sensor);
    doc_print("stopped\n");
}
