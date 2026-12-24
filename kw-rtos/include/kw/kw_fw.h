/* kw-rtos event framework: pooled events, active objects (actors) with a
 * flat state machine, publish/subscribe and time events. */
#ifndef KW_FW_H
#define KW_FW_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Base event. Application events embed it as their FIRST member. */
typedef struct kw_event {
    uint16_t sig;
    uint8_t pool;    /* 0 = static event (never freed) */
    uint8_t ref;
} kw_event_t;

enum {
    KW_SIG_ENTRY = 1,   /* delivered when a state is entered */
    KW_SIG_EXIT,        /* delivered when a state is left */
    KW_SIG_USER = 8     /* first application signal */
};

/* State handler return values. */
#define KW_HANDLED    0
#define KW_IGNORED    1
#define KW_TRANSITION 2
/* return KW_TRAN(me, next_state); from a state handler to change state. */
#define KW_TRAN(me, target) \
    (((kw_actor_t *)(me))->next = (target), KW_TRANSITION)

struct kw_actor;
typedef int (*kw_state_t)(struct kw_actor *me, const kw_event_t *e);

/* Active object: a thread, an event queue and a state machine. Application
 * actors embed it as their FIRST member. Events are handled one at a time
 * (run to completion), so actor data needs no locking. */
typedef struct kw_actor {
    kw_thread_t thread;
    kw_msgq_t queue;
    kw_state_t state, next;
    uint8_t id;
} kw_actor_t;

/* Prepares the framework: no pool, no actor, no subscription. Once, after kw_kernel_init() and before every other call of this
 * header. Boot or thread context. */
void kw_fw_init(void);

/* Adds a pool of nblk blocks of blk_size bytes for the events of kw_event_new(), which takes the smallest block that fits.
 *   mem        the storage, as for kw_pool_init(); it belongs to the pool from now on
 *   blk_size   bytes, larger than that of the pool added before
 * KW_OK; KW_EINVAL: not larger, or not a size for kw_pool_init(); KW_ENOMEM: there are KW_CFG_FW_MAX_POOLS pools already.
 * Boot or thread context, one caller at a time, before the first kw_event_new(). */
int kw_fw_pool_add(void *mem, uint32_t blk_size, uint32_t nblk);
/* Allocate an event of `size` bytes (>= sizeof(kw_event_t)); NULL if none. */
kw_event_t *kw_event_new(uint32_t size, uint16_t sig);
/* Drop one reference; frees a pooled event when unreferenced. */
void kw_event_gc(const kw_event_t *e);

/* Starts the actor `a`: a thread that calls the state handler for one event after the other, in the order in which they came.
 *   name, prio, affinity, stack, stack_size   of the thread, as for kw_thread_create(); stack_size in bytes
 *   qbuf, qlen   storage for the queue: qlen pointers, at least 1
 *   initial      the first state; its handler gets KW_SIG_ENTRY before any other event
 * KW_OK; KW_EINVAL: an argument is NULL or 0, or one that kw_thread_create() refuses; KW_ENOMEM: there have been
 * KW_CFG_FW_MAX_ACTORS calls with good arguments. `a`, the stack and qbuf stay in use for ever. Boot or thread context. */
int kw_actor_start(kw_actor_t *a, const char *name, uint8_t prio,
                   uint32_t affinity, void *stack, uint32_t stack_size,
                   const kw_event_t **qbuf, uint32_t qlen, kw_state_t initial);
/* Queue an event to one actor. ISR-safe. Always consumes the event: on
 * failure (queue full) the event is released and KW_EAGAIN is returned. */
int kw_actor_post(kw_actor_t *a, const kw_event_t *e);

/* From now on kw_publish() delivers events with the signal `sig` to `a`, which has been started. Twice is the same as once.
 * KW_OK; KW_EINVAL: sig is KW_CFG_FW_MAX_SIG or more. Any context. */
int kw_subscribe(kw_actor_t *a, uint16_t sig);
/* Ends that. An event that was published before may still arrive. KW_OK, also if `a` has not subscribed; KW_EINVAL: sig is
 * KW_CFG_FW_MAX_SIG or more. Any context. */
int kw_unsubscribe(kw_actor_t *a, uint16_t sig);
/* Deliver an event to every subscriber of its signal. ISR-safe. Returns the
 * number of actors whose queue was full; KW_EINVAL: its signal is KW_CFG_FW_MAX_SIG or more, and the event is released. */
int kw_publish(const kw_event_t *e);

/* Time event: posts a static event to an actor after a delay / periodically. */
typedef struct kw_tevent {
    kw_timer_t timer;
    kw_actor_t *target;
    kw_event_t evt;
} kw_tevent_t;
/* Prepares `te`: it will post an event with the signal `sig` to `target`. Any context. */
void kw_tevent_init(kw_tevent_t *te, kw_actor_t *target, uint16_t sig);
/* Posts the event after `delay` ticks and then every `period` ticks (0: once), as kw_timer_start() does. Any context. */
static inline int kw_tevent_arm(kw_tevent_t *te, uint32_t delay, uint32_t period)
{
    return kw_timer_start(&te->timer, delay, period);
}
/* No more events from `te`, as kw_timer_stop() does. Any context. */
static inline int kw_tevent_disarm(kw_tevent_t *te) { return kw_timer_stop(&te->timer); }

#ifdef __cplusplus
}
#endif
#endif /* KW_FW_H */
