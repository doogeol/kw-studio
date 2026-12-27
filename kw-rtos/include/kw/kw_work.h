/**
 * @file
 * \~english @brief kw-rtos work queues: defer work from an ISR (or any context) to a thread.
 *           The names of the contexts (thread, interrupt, boot, any) are those of kw/kw.h.
 * \~korean  @brief kw-rtos 작업 큐는 ISR이나 다른 환경에서 요청한 작업을 나중에 스레드에서 실행한다.
 *           호출 환경의 이름(thread, interrupt, boot, any)은 kw/kw.h와 같다.
 */
#ifndef KW_WORK_H
#define KW_WORK_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_work;
/**
 * \~english @brief A handler.
 *           It runs in the thread of the queue and may block, but then holds up the work behind it. The kernel does not touch
 *           *work after the call: the handler may free it.
 * \~korean  @brief 작업 핸들러다.
 *           큐의 스레드에서 실행되며 대기할 수 있지만 그동안 뒤의 작업이 밀린다. 호출 후에는 커널이 *work에 접근하지 않으므로
 *           핸들러에서 해제해도 된다.
 */
typedef void (*kw_work_fn)(struct kw_work *work);

/**
 * \~english @brief Embed in your own struct to pass context (use offsetof to get back).
 * \~korean  @brief 문맥을 전달하려면 사용자 구조체 안에 넣는다.
 *           원래 구조체는 offsetof로 찾는다.
 */
typedef struct kw_work {
    void *link;                 /**<
         * \~english @brief queue link: must stay first
         * \~korean  @brief 큐 링크는 반드시 첫 멤버여야 한다
         */
    kw_work_fn fn;
    uint32_t pending;           /**<
         * \~english @brief queued and not yet started
         * \~korean  @brief 큐에 들어갔으며 아직 시작하지 않음
         */
} kw_work_t;

/**
 * \~english @brief A queue with its worker thread.
 *           Kernel use.
 * \~korean  @brief 작업 스레드가 있는 큐다.
 *           커널 내부용이다.
 */
typedef struct kw_workq {
    kw_thread_t thread;
    kw_queue_t queue;
#if KW_CFG_MODULES
    /**
     * \~english @brief What the worker executes now.
     *           running == NULL: nothing, or it is between two items.
     * \~korean  @brief 작업 스레드가 현재 실행 중인 작업이다.
     *           running == NULL이면 작업이 없거나 두 작업 사이다.
     */
    const kw_work_t *volatile item;
    kw_work_fn volatile running;
#endif
} kw_workq_t;

/**
 * \~english @brief Work with a delay.
 *           The handler gets a pointer to `work`, the first member.
 * \~korean  @brief 지연 작업이다.
 *           핸들러는 첫 멤버 `work`의 포인터를 받는다.
 */
typedef struct kw_dwork {
    kw_work_t work;
    kw_timer_t timer;
    kw_workq_t *wq;
} kw_dwork_t;

/**
 * \~english @brief Start a queue.
 *           The arguments are those of kw_thread_create() for its worker thread. KW_OK or KW_EINVAL. Any context.
 * \~korean  @brief 큐를 시작한다.
 *           인자는 작업 스레드에 대한 kw_thread_create()의 인자와 같다. KW_OK 또는 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수
 *           있다.
 */
int kw_workq_start(kw_workq_t *wq, const char *name, void *stack,
                   uint32_t stack_size, uint8_t prio, uint32_t affinity);
/**
 * \~english @brief Prepare a work item, while it is in no queue.
 *           Any context.
 * \~korean  @brief 어느 큐에도 들어 있지 않은 작업 항목을 준비한다.
 *           모든 환경에서 호출할 수 있다.
 */
void kw_work_init(kw_work_t *w, kw_work_fn fn);
/**
 * \~english @brief Queue the work.
 *           Returns 1 if queued, 0 if it was already pending (it then runs once). A handler may resubmit its own work. Any
 *           context.
 * \~korean  @brief 작업을 큐에 넣는다.
 *           새로 넣으면 1, 이미 대기 중이면 0을 반환하며 이때는 한 번만 실행한다. 핸들러가 자기 작업을 다시 제출해도 된다. 모든
 *           환경에서 호출할 수 있다.
 */
int kw_work_submit(kw_workq_t *wq, kw_work_t *w);
/**
 * \~english @brief Take work back.
 *           Returns 1 if it was waiting in the queue: this submission will not run. Returns 0 if it was not: the worker has
 *           already taken it, so its handler runs now or is about to, or has returned; or it was never submitted. Work that was
 *           submitted again by or during its handler can give 1 while that handler still runs. kw_workq_flush() waits for a
 *           handler. The search goes through the queue with interrupts masked. Any context.
 * \~korean  @brief 작업을 취소한다.
 *           큐에서 대기 중이었다면 1을 반환하고 해당 제출 건은 실행하지 않는다. 아니면 0을 반환한다. 작업 스레드가 이미 가져가
 *           핸들러가 실행 중이거나 곧 실행되거나 이미 반환했을 수도 있고, 처음부터 제출되지 않았을 수도 있다. 핸들러가 직접 또는
 *           실행 중에 다른 쪽에서 다시 제출한 작업은 그 핸들러가 여전히 실행 중이어도 1을 반환할 수 있다. 핸들러가 끝나기를
 *           기다릴 때는 kw_workq_flush()를 쓴다. 인터럽트를 막고 큐를 순회해 찾는다. 모든 환경에서 호출할 수 있다.
 */
int kw_work_cancel(kw_workq_t *wq, kw_work_t *w);
/**
 * \~english @brief Wait until everything queued before this call has run.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN with KW_NO_WAIT, KW_EISR where blocking is not allowed. After the time is up it still
 *           waits for the handler that is running. Thread context, but not from a handler of the same queue.
 * \~korean  @brief 호출 전에 큐에 들어간 작업이 모두 실행될 때까지 기다린다.
 *           KW_OK 또는 KW_ETIMEOUT을 반환하며 KW_NO_WAIT면 KW_EAGAIN, 대기가 허용되지 않으면 KW_EISR을 반환한다. 시간이 끝나도
 *           이미 실행 중인 핸들러는 기다린다. 스레드에서 호출하되 같은 큐의 핸들러에서는 호출하지 않는다.
 */
int kw_workq_flush(kw_workq_t *wq, uint32_t timeout);

/**
 * \~english @brief Prepare delayed work, while it is not scheduled.
 *           Any context.
 * \~korean  @brief 실행이 예약되지 않은 상태에서 지연 작업을 준비한다.
 *           모든 환경에서 호출할 수 있다.
 */
void kw_dwork_init(kw_dwork_t *dw, kw_work_fn fn);
/**
 * \~english @brief Queue the work after `delay` ticks (restarts the delay if already scheduled).
 *           0: at once, with the result of kw_work_submit(); else KW_OK. Any context.
 * \~korean  @brief `delay` tick 뒤에 작업을 큐에 넣는다.
 *           이미 예약돼 있으면 지연 시간을 다시 센다. 0이면 바로 넣고 kw_work_submit()의 결과를 반환한다. 그 밖에는 KW_OK를
 *           반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_dwork_schedule(kw_workq_t *wq, kw_dwork_t *dw, uint32_t delay);
/**
 * \~english @brief Stop the delay and take the work out of its queue.
 *           Returns 1 if it stopped anything, a delay that still ran or work that waited in the queue, else 0: as with
 *           kw_work_cancel() the worker has taken it, or it was not scheduled. After the return nothing queues the work until
 *           somebody schedules or submits it again, on any number of cores. The handler of an earlier start may still run:
 *           kw_workq_flush(). Any context.
 * \~korean  @brief 지연을 멈추고 큐에서 작업을 꺼낸다.
 *           지연 중이거나 큐에서 기다리던 작업을 하나라도 멈추면 1을 반환한다. kw_work_cancel()과 마찬가지로 작업 스레드가
 *           가져갔거나 예약되지 않았으면 0을 반환한다. 코어 수와 무관하게 반환 후 다시 예약하거나 제출하기 전까지 이 작업은 큐에
 *           들어가지 않는다. 앞서 시작한 핸들러가 계속 실행 중일 수 있으므로 kw_workq_flush()를 참고한다. 모든 환경에서 호출할 수
 *           있다.
 */
int kw_dwork_cancel(kw_dwork_t *dw);

/**
 * \~english @brief System work queue: one shared worker thread.
 *           Start it once after kw_kernel_init(); stack size and priority come from kw_config.h. KW_OK or KW_EINVAL. Any context.
 * \~korean  @brief 시스템 작업 큐는 작업 스레드 하나를 공유한다.
 *           kw_kernel_init() 뒤에 한 번 시작한다. 스택 크기와 우선순위는 kw_config.h에서 정한다. KW_OK 또는 KW_EINVAL을 반환한다.
 *           모든 환경에서 호출할 수 있다.
 */
extern kw_workq_t kw_sys_workq;
int kw_sys_workq_start(void);

#if KW_CFG_MODULES
/**
 * \~english @brief For the module loader: cancel queued work whose object or handler lies in [lo, hi), and all work on queues
 *           that lie in it.
 *           Returns the number cancelled, or -1 from the moment an item of the range leaves its queue until its handler has
 *           returned, and for a moment while a worker is between two items of others: call again. A queue in the range needs no
 *           other care, it is gone when its thread is (kw_thread_scan_range()). A thread in kw_workq_flush() on such a queue
 *           waits for ever. Thread context, does not block.
 * \~korean  @brief 모듈 로더가 객체나 핸들러가 [lo, hi)에 있는 대기 작업과 해당 범위에 있는 큐의 모든 작업을 취소할 때 쓴다.
 *           취소한 개수를 반환한다. 범위 안의 항목이 큐를 떠난 순간부터 핸들러가 반환할 때까지, 또는 작업 스레드가 다른 두 항목
 *           사이에 있는 잠깐 동안에는 -1을 반환하므로 다시 호출한다. 범위 안의 큐는 스레드가 사라지면 함께 없어져 별도로 처리할
 *           필요가 없다(kw_thread_scan_range()). 그런 큐에서 kw_workq_flush() 중인 스레드는 영원히 기다린다. 스레드에서 호출하며
 *           대기하지 않는다.
 */
int kw_work_purge_range(uintptr_t lo, uintptr_t hi);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_WORK_H / KW_WORK_H 끝 */
