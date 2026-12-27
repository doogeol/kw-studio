/* Cycles of further paths of the kernel, measured on scripts/kwemu by cost2.py in the way of cost.c.
 * cost2.py가 cost.c와 같은 방식으로 scripts/kwemu에서 커널의 추가 경로에 걸리는 사이클 수를 잰다. */
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_work.h>
#include <kw/reg.h>
#include "../../target/test_host.h"

#define MARK        0x40003000u
#define END         0x80u
#define TIMES       4
#define PATH(id, before, call) do { \
        for (int n_ = 0; n_ < TIMES; n_++) { \
            before; \
            kw_reg_write32(MARK, id); \
            call; \
            kw_reg_write32(MARK, (id) | END); \
        } \
    } while (0)

static kw_poll_event_t ev[8];
static kw_sem_t sems[8];
static kw_poll_signal_t sig;
static kw_workq_t wq;
static kw_work_t work;
static kw_dwork_t dwork;
static kw_pipe_t pipe;
static uint8_t pipe_buf[64], data[16];
static kw_ring_t ring;
static uint8_t ring_buf[64];
static kw_thread_t main_thread;
static uint32_t main_stack[384] __attribute__((aligned(8))), wq_stack[128] __attribute__((aligned(8)));
KW_USED volatile uint32_t sink;

static void nothing(kw_work_t *w) { (void)w; }

static void run(void *arg)
{
    (void)arg;
    PATH(0, , );
    PATH(1, , sink = (uint32_t)kw_poll(ev, 1, KW_NO_WAIT));
    PATH(2, , sink = (uint32_t)kw_poll(ev, 2, KW_NO_WAIT));
    PATH(3, , sink = (uint32_t)kw_poll(ev, 4, KW_NO_WAIT));
    PATH(4, , sink = (uint32_t)kw_poll(ev, 8, KW_NO_WAIT));
    PATH(5, , (void)kw_poll_signal_raise(&sig, 1));
    PATH(6, , kw_poll_signal_reset(&sig));
    PATH(10, , (void)kw_pipe_write(&pipe, data, sizeof data, KW_NO_WAIT));
    PATH(11, , (void)kw_pipe_read(&pipe, data, sizeof data, KW_NO_WAIT));
    PATH(12, , (void)kw_ring_put(&ring, data, sizeof data));
    PATH(13, , (void)kw_ring_get(&ring, data, sizeof data));
    /* The worker is less urgent than this thread and bound to its core: a submission only queues.
     * 작업 스레드는 이 스레드보다 우선순위가 낮고 같은 코어에 묶여 있어 제출하면 큐에 들어가기만 한다. */
    PATH(20, , (void)kw_work_submit(&wq, &work); (void)kw_work_cancel(&wq, &work));
    PATH(21, (void)kw_work_submit(&wq, &work), (void)kw_work_submit(&wq, &work));
    (void)kw_work_cancel(&wq, &work);
    PATH(22, , (void)kw_dwork_schedule(&wq, &dwork, 100); (void)kw_dwork_cancel(&dwork));
    PATH(23, , (void)kw_workq_flush(&wq, KW_FOREVER));
    test_exit(0);
}

int main(void)
{
    kw_kernel_init();
    for (uint32_t i = 0; i < 8; i++) {
        kw_sem_init(&sems[i], 0, 1);
        kw_poll_event_init(&ev[i], KW_POLL_SEM, &sems[i], 0);
    }
    kw_poll_signal_init(&sig);
    kw_pipe_init(&pipe, pipe_buf, sizeof pipe_buf);
    (void)kw_ring_init(&ring, ring_buf, sizeof ring_buf);
    kw_work_init(&work, nothing);
    kw_dwork_init(&dwork, nothing);
    if (kw_thread_create(&main_thread, "main", run, NULL, main_stack, sizeof main_stack, 3, KW_CORE(0)) != KW_OK ||
        kw_workq_start(&wq, "wq", wq_stack, sizeof wq_stack, 4, KW_CORE(0)) != KW_OK)
        test_exit(2);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
