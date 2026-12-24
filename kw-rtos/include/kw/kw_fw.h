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

void kw_fw_init(void);

/* Register an event pool. Call in ascending block-size order. */
int kw_fw_pool_add(void *mem, uint32_t blk_size, uint32_t nblk);
/* Allocate an event of `size` bytes (>= sizeof(kw_event_t)); NULL if none. */
kw_event_t *kw_event_new(uint32_t size, uint16_t sig);
/* Drop one reference; frees a pooled event when unreferenced. */
void kw_event_gc(const kw_event_t *e);

/* qbuf: storage for `qlen` event pointers. initial: first state. */
int kw_actor_start(kw_actor_t *a, const char *name, uint8_t prio,
                   uint32_t affinity, void *stack, uint32_t stack_size,
                   const kw_event_t **qbuf, uint32_t qlen, kw_state_t initial);
/* Queue an event to one actor. ISR-safe. Always consumes the event: on
 * failure (queue full) the event is released and KW_EAGAIN is returned. */
int kw_actor_post(kw_actor_t *a, const kw_event_t *e);

int kw_subscribe(kw_actor_t *a, uint16_t sig);
int kw_unsubscribe(kw_actor_t *a, uint16_t sig);
/* Deliver an event to every subscriber of its signal. ISR-safe. Returns the
 * number of actors whose queue was full. */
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
