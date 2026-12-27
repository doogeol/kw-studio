/* doc/kernel/work.md: what cancel and flush say, and how a driver stops its work.
 * doc/kernel/work.md의 예제다. cancel과 flush의 반환 의미와 드라이버가 작업을 멈추는 방법을 보여 준다. */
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
    (void)kw_sem_take(&gate, KW_FOREVER);           /* the example decides when it ends / 예제가 종료 시점을 정한다. */
}

static void quick_handler(kw_work_t *w) { (void)w; quick_runs++; }
/* doc:end handlers */

static void results(void)
{
    /* doc:begin results */
    (void)kw_work_submit(&queue, &slow);
    (void)kw_sem_take(&entered, KW_FOREVER);        /* from here on slow_handler() is running
                                                     * 이제 slow_handler()가 실행 중이다. */
    (void)kw_work_submit(&queue, &quick);           /* waits behind it / 그 뒤에서 기다린다. */

    doc_print("submit quick again: %d\n", kw_work_submit(&queue, &quick));      /* 0: it is queued, one run is enough
         * 0이면 이미 큐에 있어 한 번 실행하면 된다. */
    doc_print("cancel quick: %d\n", kw_work_cancel(&queue, &quick));            /* 1: it will not run / 1이면 실행되지 않는다. */
    doc_print("cancel slow: %d\n", kw_work_cancel(&queue, &slow));              /* 0: too late, it runs
         * 0이면 이미 늦었다. 작업이 실행 중이다. */
    doc_print("submit slow: %d\n", kw_work_submit(&queue, &slow));              /* 1: once more after this run
         * 1이면 이번 실행이 끝난 뒤 한 번 더 실행한다. */
    doc_print("flush without waiting: %d\n", kw_workq_flush(&queue, KW_NO_WAIT));                /* KW_EAGAIN: not empty
         * KW_EAGAIN이면 비어 있지 않다. */
    /* doc:end results */
}

/* doc:begin stop */
struct sensor {
    kw_work_t read;                                 /* submitted by the interrupt handler / 인터럽트 핸들러가 제출한다. */
    kw_dwork_t retry;                               /* submitted by its timer / 해당 타이머가 제출한다. */
    kw_atomic_t stopping;
    uint32_t reads;
};
static struct sensor sensor;

static void sensor_read(struct sensor *s)
{
    if (kw_atomic_get(&s->stopping) == 0u)          /* a late run finds the flag and leaves the device alone
                                                     * 뒤늦게 실행되더라도 플래그를 보고 장치를 건드리지 않는다. */
        s->reads++;
}

static void read_handler(kw_work_t *w)  { sensor_read((struct sensor *)((char *)w - offsetof(struct sensor, read))); }
static void retry_handler(kw_work_t *w) { sensor_read((struct sensor *)((char *)w - offsetof(struct sensor, retry))); }

static void sensor_stop(struct sensor *s)           /* thread context, but not a handler of this queue
                                                     * 스레드 문맥에서 호출하되 이 큐의 핸들러에서는 호출하지 않는다. */
{
    /* first of all the driver masks its interrupt line: nobody submits `read` any more
     * 드라이버가 먼저 인터럽트 라인을 마스킹한다. 이제 아무도 read를 제출하지 않는다. */
    kw_atomic_set(&s->stopping, 1);
    (void)kw_dwork_cancel(&s->retry);
    (void)kw_work_cancel(&queue, &s->read);
    (void)kw_workq_flush(&queue, KW_FOREVER);       /* the handler that is running now has returned
                                                     * 실행 중이던 핸들러가 반환했다. */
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
    (void)kw_sem_give(&gate);                       /* the first run ends, the second one begins
                                                     * 첫 실행이 끝나고 두 번째 실행이 시작된다. */
    (void)kw_sem_take(&entered, KW_FOREVER);
    (void)kw_sem_give(&gate);
    (void)kw_workq_flush(&queue, KW_FOREVER);       /* everything that was queued before this call has run
                                                     * 이 호출 전에 큐에 있던 작업은 모두 실행됐다. */
    doc_print("slow ran %u times, quick %u times\n", slow_runs, quick_runs);
    /* doc:end drain */

    /* doc:begin delayed */
    kw_work_init(&sensor.read, read_handler);
    kw_dwork_init(&sensor.retry, retry_handler);
    (void)kw_dwork_schedule(&queue, &sensor.retry, KW_MS(20));
    doc_print("cancel retry: %d\n", kw_dwork_cancel(&sensor.retry));    /* 1: the delay was still running
         * 1이면 지연 시간이 아직 지나지 않았다. */
    (void)kw_thread_sleep(KW_MS(40));
    doc_print("reads: %u\n", sensor.reads);                             /* and still it does not come
         * 그런데도 여전히 오지 않는다. */
    /* doc:end delayed */
    (void)kw_work_submit(&queue, &sensor.read);
    sensor_stop(&sensor);
    doc_print("stopped\n");
}
