/**
 * @file
 * \~english @brief kw-rtos event framework: pooled events, active objects (actors) with a flat state machine, publish/subscribe
 *           and time events.
 * \~korean  @brief kw-rtos 이벤트 프레임워크는 풀에서 할당한 이벤트, 단일 계층 상태 머신을 갖는 능동 객체(액터), 발행과 구독,
 *           시간 이벤트를 제공한다.
 */
#ifndef KW_FW_H
#define KW_FW_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Base event.
 *           Application events embed it as their FIRST member.
 * \~korean  @brief 기본 이벤트다.
 *           앱 이벤트의 첫 멤버로 넣는다.
 */
typedef struct kw_event {
    uint16_t sig;
    uint8_t pool;    /**<
         * \~english @brief 0 = static event (never freed)
         * \~korean  @brief 0이면 정적 이벤트로 해제하지 않는다.
         */
    uint8_t ref;
} kw_event_t;

enum {
    KW_SIG_ENTRY = 1,   /**<
         * \~english @brief delivered when a state is entered
         * \~korean  @brief 상태에 진입할 때 전달한다.
         */
    KW_SIG_EXIT,        /**<
         * \~english @brief delivered when a state is left
         * \~korean  @brief 상태에서 나올 때 전달한다.
         */
    KW_SIG_USER = 8     /**<
         * \~english @brief first application signal
         * \~korean  @brief 앱에서 쓰는 첫 시그널
         */
};

/**
 * \~english @brief State handler return values.
 * \~korean  @brief 상태 핸들러의 반환값이다.
 */
#define KW_HANDLED    0
#define KW_IGNORED    1
#define KW_TRANSITION 2
/**
 * \~english @brief return KW_TRAN(me, next_state); from a state handler to change state.
 * \~korean  @brief 상태를 바꾸려면 상태 핸들러에서 return KW_TRAN(me, next_state);를 쓴다.
 */
#define KW_TRAN(me, target) \
    (((kw_actor_t *)(me))->next = (target), KW_TRANSITION)

struct kw_actor;
typedef int (*kw_state_t)(struct kw_actor *me, const kw_event_t *e);

/**
 * \~english @brief Active object: a thread, an event queue and a state machine.
 *           Application actors embed it as their FIRST member. Events are handled one at a time (run to completion), so actor
 *           data needs no locking.
 * \~korean  @brief 능동 객체는 스레드, 이벤트 큐, 상태 머신으로 구성된다.
 *           앱 액터의 첫 멤버로 넣는다. 한 번에 이벤트 하나를 끝까지 처리하므로 액터 데이터에는 잠금이 필요 없다.
 */
typedef struct kw_actor {
    kw_thread_t thread;
    kw_msgq_t queue;
    kw_state_t state, next;
    uint8_t id;
} kw_actor_t;

/**
 * \~english @brief Prepares the framework: no pool, no actor, no subscription.
 *           Once, after kw_kernel_init() and before every other call of this header. Boot or thread context.
 * \~korean  @brief 풀, 액터, 구독이 하나도 없는 초기 상태로 프레임워크를 준비한다.
 *           kw_kernel_init() 후 이 헤더의 다른 함수보다 먼저 한 번 호출한다. 부팅 중이나 스레드에서 호출한다.
 */
void kw_fw_init(void);

/**
 * \~english @brief Adds a pool of nblk blocks of blk_size bytes for the events of kw_event_new(), which takes the smallest block
 *           that fits.
 *             mem        the storage, as for kw_pool_init(); it belongs to the pool from now on
 *           blk_size   bytes, larger than that of the pool added before KW_OK; KW_EINVAL: not larger, or not a size for
 *                      kw_pool_init(); KW_ENOMEM: there are KW_CFG_FW_MAX_POOLS pools already. Boot or thread context, one caller
 *                      at a time, before the first kw_event_new().
 * \~korean  @brief kw_event_new()에서 사용할 blk_size바이트 블록 nblk개짜리 풀을 추가한다.
 *           kw_event_new()는 크기가 맞는 가장 작은 블록을 고른다. mem은 kw_pool_init()과 같은 저장 공간이며 이후 풀에 속한다.
 *           blk_size는 바이트 단위로 직전에 추가한 풀보다 커야 한다. 성공하면 KW_OK, 크기가 더 크지 않거나 kw_pool_init()이
 *           허용하지 않는 크기면 KW_EINVAL, 이미 KW_CFG_FW_MAX_POOLS개가 있으면 KW_ENOMEM이다. 첫 kw_event_new() 전에 부팅 중이나
 *           스레드에서 한 번에 한 호출자만 호출한다.
 */
int kw_fw_pool_add(void *mem, uint32_t blk_size, uint32_t nblk);
/**
 * \~english @brief Allocate an event of `size` bytes (>= sizeof(kw_event_t)); NULL if none.
 * \~korean  @brief `size`바이트(>= sizeof(kw_event_t)) 이벤트를 할당한다.
 *           없으면 NULL이다.
 */
kw_event_t *kw_event_new(uint32_t size, uint16_t sig);
/**
 * \~english @brief Drop one reference; frees a pooled event when unreferenced.
 * \~korean  @brief 참조 하나를 놓는다.
 *           풀 이벤트의 참조가 더 없으면 해제한다.
 */
void kw_event_gc(const kw_event_t *e);

/**
 * \~english @brief Starts the actor `a`: a thread that calls the state handler for one event after the other, in the order in
 *           which they came.
 *             name, prio, affinity, stack, stack_size   of the thread, as for kw_thread_create(); stack_size in bytes
 *             qbuf, qlen   storage for the queue: qlen pointers, at least 1
 *           initial      the first state; its handler gets KW_SIG_ENTRY before any other event KW_OK; KW_EINVAL: an argument is
 *                        NULL or 0, or one that kw_thread_create() refuses; KW_ENOMEM: there have been KW_CFG_FW_MAX_ACTORS calls
 *                        with good arguments. `a`, the stack and qbuf stay in use for ever. Boot or thread context.
 * \~korean  @brief 액터 `a`를 시작한다.
 *           스레드가 이벤트 도착 순서로 하나씩 상태 핸들러를 호출한다. 스레드의 name, prio, affinity, stack, stack_size는
 *           kw_thread_create()와 같고 stack_size는 바이트 단위다. qbuf와 qlen은 큐 저장 공간으로 포인터 qlen개이며 최소 1개다.
 *           initial은 첫 상태이며 핸들러는 다른 이벤트에 앞서 KW_SIG_ENTRY를 받는다. 성공하면 KW_OK, 인자가 NULL이나 0이거나
 *           kw_thread_create()가 거부하는 값이면 KW_EINVAL, 유효한 인자로 이미 KW_CFG_FW_MAX_ACTORS번 호출했으면 KW_ENOMEM이다.
 *           `a`, 스택, qbuf는 계속 사용한다. 부팅 중이나 스레드에서 호출한다.
 */
int kw_actor_start(kw_actor_t *a, const char *name, uint8_t prio,
                   uint32_t affinity, void *stack, uint32_t stack_size,
                   const kw_event_t **qbuf, uint32_t qlen, kw_state_t initial);
/**
 * \~english @brief Queue an event to one actor.
 *           ISR-safe. Always consumes the event: on failure (queue full) the event is released and KW_EAGAIN is returned.
 * \~korean  @brief 액터 하나의 큐에 이벤트를 넣는다.
 *           ISR에서도 안전하다. 항상 이벤트를 소비하며 큐가 가득 차 실패하면 이벤트를 해제하고 KW_EAGAIN을 반환한다.
 */
int kw_actor_post(kw_actor_t *a, const kw_event_t *e);

/**
 * \~english @brief From now on kw_publish() delivers events with the signal `sig` to `a`, which has been started.
 *           Twice is the same as once. KW_OK; KW_EINVAL: sig is KW_CFG_FW_MAX_SIG or more. Any context.
 * \~korean  @brief 이후 kw_publish()는 시그널이 `sig`인 이벤트를 이미 시작된 `a`에 전달한다.
 *           두 번 호출해도 한 번과 같다. 성공하면 KW_OK, sig가 KW_CFG_FW_MAX_SIG 이상이면 KW_EINVAL이다. 어떤 실행 문맥에서도
 *           호출할 수 있다.
 */
int kw_subscribe(kw_actor_t *a, uint16_t sig);
/**
 * \~english @brief Ends that.
 *           An event that was published before may still arrive. KW_OK, also if `a` has not subscribed; KW_EINVAL: sig is
 *           KW_CFG_FW_MAX_SIG or more. Any context.
 * \~korean  @brief 구독을 끝낸다.
 *           앞서 발행한 이벤트는 여전히 도착할 수 있다. `a`가 구독하지 않았어도 KW_OK다. sig가 KW_CFG_FW_MAX_SIG 이상이면
 *           KW_EINVAL이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_unsubscribe(kw_actor_t *a, uint16_t sig);
/**
 * \~english @brief Deliver an event to every subscriber of its signal.
 *           ISR-safe. Returns the number of actors whose queue was full; KW_EINVAL: its signal is KW_CFG_FW_MAX_SIG or more, and
 *           the event is released.
 * \~korean  @brief 시그널 구독자 모두에게 이벤트를 전달한다.
 *           ISR에서도 안전하다. 큐가 가득 찬 액터 수를 반환한다. 시그널이 KW_CFG_FW_MAX_SIG 이상이면 이벤트를 해제하고
 *           KW_EINVAL을 반환한다.
 */
int kw_publish(const kw_event_t *e);

/**
 * \~english @brief Time event: posts a static event to an actor after a delay / periodically.
 * \~korean  @brief 시간 이벤트는 일정 시간이 지나거나 주기마다 정적 이벤트를 액터에 보낸다.
 */
typedef struct kw_tevent {
    kw_timer_t timer;
    kw_actor_t *target;
    kw_event_t evt;
} kw_tevent_t;
/**
 * \~english @brief Prepares `te`: it will post an event with the signal `sig` to `target`.
 *           Any context.
 * \~korean  @brief `target`에 시그널 `sig`인 이벤트를 보낼 `te`를 준비한다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_tevent_init(kw_tevent_t *te, kw_actor_t *target, uint16_t sig);
/**
 * \~english @brief Posts the event after `delay` ticks and then every `period` ticks (0: once), as kw_timer_start() does.
 *           Any context.
 * \~korean  @brief kw_timer_start()처럼 `delay`틱 뒤에 이벤트를 보내고 이후 `period`틱마다 보낸다.
 *           0이면 한 번만 보낸다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
static inline int kw_tevent_arm(kw_tevent_t *te, uint32_t delay, uint32_t period)
{
    return kw_timer_start(&te->timer, delay, period);
}
/**
 * \~english @brief No more events from `te`, as kw_timer_stop() does.
 *           Any context.
 * \~korean  @brief kw_timer_stop()처럼 `te`에서 더는 이벤트를 보내지 않는다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
static inline int kw_tevent_disarm(kw_tevent_t *te) { return kw_timer_stop(&te->timer); }

#ifdef __cplusplus
}
#endif
#endif /* KW_FW_H / KW_FW_H 헤더 가드 끝. */
