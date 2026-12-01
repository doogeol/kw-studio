/* kw-rtos: SMP preemptive round-robin RTOS kernel. Public API. */
#ifndef KW_H
#define KW_H

#include <stddef.h>
#include <stdint.h>
#include "kw/kw_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- result codes ------------------------------------------------------ */
#define KW_OK        0
#define KW_ETIMEOUT (-1)   /* timeout expired while waiting */
#define KW_EAGAIN   (-2)   /* would block and KW_NO_WAIT was given */
#define KW_EINVAL   (-3)   /* bad argument */
#define KW_EISR     (-4)   /* blocking call not allowed from an ISR */
#define KW_EPERM    (-5)   /* caller does not own the object */
#define KW_ENOMEM   (-6)   /* pool exhausted */

/* ---- time -------------------------------------------------------------- */
typedef uint64_t kw_tick_t;
#define KW_NO_WAIT  0u
#define KW_FOREVER  0xFFFFFFFFu
#define KW_MS(ms)   ((uint32_t)(((uint64_t)(ms) * KW_CFG_TICK_HZ + 999u) / 1000u))

/* ---- priorities / affinity --------------------------------------------- */
#define KW_PRIO_HIGHEST 0
#define KW_PRIO_LOWEST  (KW_CFG_PRIO_LEVELS - 1)
#define KW_AFFINITY_ANY 0xFFFFFFFFu
#define KW_CORE(n)      (1u << (n))

/* ---- intrusive list ---------------------------------------------------- */
typedef struct kw_node {
    struct kw_node *next, *prev;
} kw_node_t;
typedef kw_node_t kw_list_t;

struct kw_timeout {
    kw_node_t node;
    kw_tick_t deadline;
    uint8_t active;
    uint8_t kind;
};

struct kw_mutex;

/* ---- thread ------------------------------------------------------------ */
typedef struct kw_thread {
    void *sp;                    /* saved context; owned by the port */
    kw_node_t node;              /* ready queue or wait queue link */
    struct kw_timeout timeout;
    kw_list_t *waitq;
    const char *name;
    void (*entry)(void *);
    void *arg;
    uint32_t *stack_base;
    uint32_t stack_size;
    uint32_t affinity;
    uint32_t wait_bits;
    void *wait_data;
    struct kw_mutex *blocked_on;
    struct kw_mutex *owned;
    int wait_result;
    uint16_t slice_left;
    uint8_t prio;                /* effective priority */
    uint8_t base_prio;           /* priority set by the application */
    uint8_t state;
    uint8_t cpu;
    uint8_t yield_req;
    uint8_t wait_opt;
    uint8_t suspend_req;
    uint8_t last_cpu;
    kw_list_t joinq;             /* threads waiting in kw_thread_join() */
    kw_node_t all_node;          /* link in the list of all threads */
    uint32_t switches;           /* times scheduled in */
    uint32_t migrations;         /* times resumed on a different core */
    kw_tick_t run_ticks;         /* ticks observed running (CPU time) */
} kw_thread_t;

/* Thread states as reported by kw_thread_state() / kw_thread_get_info(). */
enum kw_thread_state {
    KW_THREAD_INACTIVE = 0,      /* never created */
    KW_THREAD_READY,             /* runnable, waiting for a core */
    KW_THREAD_RUNNING,           /* executing on a core */
    KW_THREAD_BLOCKED,           /* waiting on a kernel object */
    KW_THREAD_SUSPENDED,         /* stopped by kw_thread_suspend() */
    KW_THREAD_DEAD,              /* exited */
    KW_THREAD_SLEEPING           /* reported only: blocked on time alone */
};

typedef struct kw_thread_info {
    const kw_thread_t *thread;
    const char *name;
    uint8_t state;               /* enum kw_thread_state */
    uint8_t prio, base_prio;
    uint8_t cpu;                 /* core it runs on, else the last one (0xFF: none yet) */
    uint8_t suspend_pending;     /* suspend requested while blocked */
    uint32_t affinity;
    uint32_t stack_size, stack_unused;
    uint32_t switches, migrations;
    kw_tick_t run_ticks;
} kw_thread_info_t;

typedef struct kw_core_info {
    uint8_t online;
    const kw_thread_t *current;  /* NULL when idle */
    const char *current_name;
    uint32_t switches;           /* context switches performed on this core */
    kw_tick_t idle_ticks;        /* ticks spent in the idle thread */
} kw_core_info_t;

/* ---- kernel ------------------------------------------------------------ */
/* Call once on the boot core before anything else. */
void kw_kernel_init(void);
/* Call on EVERY core (boot core and each secondary) after kw_kernel_init().
 * Starts scheduling on the calling core. Never returns. */
void kw_kernel_start(void);

kw_tick_t kw_tick_get(void);
/* Tick interrupt entry; the port calls this on every core. */
void kw_tick_isr(void);
/* Inter-processor interrupt entry; the board IPI handler calls this. */
void kw_ipi_isr(void);
/* Bit mask of cores that have started scheduling. */
uint32_t kw_cores_online(void);
int kw_core_get_info(uint32_t core, kw_core_info_t *info);
/* Cross-core call: run fn(arg) once on every online core in core_mask, with
 * interrupts masked (interrupt context on the other cores), and return when
 * all of them are done. Thread context only; fn must be short and may use
 * only ISR-safe kw_ calls. */
int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg);
/* Fatal error hook (weak). Codes: 1 = stack overflow, 2 = kernel misuse. */
void kw_fatal_hook(int code, kw_thread_t *thread);

/* ---- threads ----------------------------------------------------------- */
/* stack: word-aligned buffer of stack_size bytes. prio: 0 = highest.
 * affinity: bit mask of allowed cores, or KW_AFFINITY_ANY. */
int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *),
                     void *arg, void *stack, uint32_t stack_size, uint8_t prio,
                     uint32_t affinity);
kw_thread_t *kw_thread_self(void);
void kw_thread_yield(void);
int kw_thread_sleep(uint32_t ticks);
int kw_thread_sleep_until(kw_tick_t deadline);
void kw_thread_exit(void);
int kw_thread_set_priority(kw_thread_t *t, uint8_t prio);
/* Stop a thread from running until kw_thread_resume(). t == NULL: the
 * caller. A blocked thread keeps waiting and is parked when it wakes up.
 * ISR-safe for other threads. Do not suspend a thread that holds a mutex. */
int kw_thread_suspend(kw_thread_t *t);
int kw_thread_resume(kw_thread_t *t);           /* ISR-safe */
/* Wait until a thread has exited and its stack and TCB can be reused. */
int kw_thread_join(kw_thread_t *t, uint32_t timeout);
/* Core migration: change the set of cores a thread may run on. Takes effect
 * immediately: a thread running on a core that is no longer allowed is moved
 * off it. When a thread changes its own affinity, the call returns on an
 * allowed core. ISR-safe. */
int kw_thread_set_affinity(kw_thread_t *t, uint32_t affinity);
uint32_t kw_thread_get_affinity(const kw_thread_t *t);
/* Pin a thread to one core (t == NULL: the caller). */
int kw_thread_migrate(kw_thread_t *t, uint32_t core);
int kw_thread_state(const kw_thread_t *t);      /* enum kw_thread_state */
int kw_thread_get_info(const kw_thread_t *t, kw_thread_info_t *info);
/* Snapshot of all live threads; returns the number written to buf. */
uint32_t kw_thread_list(kw_thread_info_t *buf, uint32_t max);
/* Bytes of the stack that were never touched (high-water mark). */
uint32_t kw_thread_stack_unused(const kw_thread_t *t);
/* Core the caller is running on right now (may change immediately after). */
uint32_t kw_core_id(void);

/* ---- semaphore --------------------------------------------------------- */
typedef struct kw_sem {
    kw_list_t waitq;
    uint32_t count, max;
} kw_sem_t;
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max);
int kw_sem_take(kw_sem_t *s, uint32_t timeout);
int kw_sem_give(kw_sem_t *s);                 /* ISR-safe */

/* ---- mutex (recursive, priority inheritance) --------------------------- */
typedef struct kw_mutex {
    kw_list_t waitq;
    kw_thread_t *owner;
    uint32_t nest;
    struct kw_mutex *next_owned;
} kw_mutex_t;
void kw_mutex_init(kw_mutex_t *m);
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout);
int kw_mutex_unlock(kw_mutex_t *m);

/* ---- event flags ------------------------------------------------------- */
#define KW_EVT_ANY   0x00u   /* wake when any requested bit is set */
#define KW_EVT_ALL   0x01u   /* wake when all requested bits are set */
#define KW_EVT_CLEAR 0x02u   /* consume the bits that satisfied the wait */
typedef struct kw_evt {
    kw_list_t waitq;
    uint32_t bits;
} kw_evt_t;
void kw_evt_init(kw_evt_t *e);
int kw_evt_set(kw_evt_t *e, uint32_t bits);   /* ISR-safe */
int kw_evt_clear(kw_evt_t *e, uint32_t bits); /* ISR-safe */
int kw_evt_wait(kw_evt_t *e, uint32_t bits, uint8_t opt, uint32_t timeout,
                uint32_t *out);

/* ---- message queue (fixed-size items, copied) -------------------------- */
typedef struct kw_msgq {
    kw_list_t rq, sq;
    uint8_t *buf;
    uint32_t item, cap, count, head, tail;
} kw_msgq_t;
void kw_msgq_init(kw_msgq_t *q, void *buf, uint32_t item_size, uint32_t cap);
int kw_msgq_send(kw_msgq_t *q, const void *item, uint32_t timeout); /* ISR-safe with KW_NO_WAIT */
int kw_msgq_recv(kw_msgq_t *q, void *item, uint32_t timeout);       /* ISR-safe with KW_NO_WAIT */
uint32_t kw_msgq_count(kw_msgq_t *q);

/* ---- fixed-block memory pool ------------------------------------------- */
typedef struct kw_pool {
    void *free;
    uint32_t blk, nfree;
} kw_pool_t;
/* blk_size >= sizeof(void*) and pointer-aligned. */
int kw_pool_init(kw_pool_t *p, void *mem, uint32_t blk_size, uint32_t nblk);
void *kw_pool_alloc(kw_pool_t *p);            /* ISR-safe, never blocks */
void kw_pool_free(kw_pool_t *p, void *blk);   /* ISR-safe */

/* ---- software timer (callback runs in tick ISR context) ---------------- */
typedef struct kw_timer {
    struct kw_timeout to;
    void (*cb)(void *);
    void *arg;
    uint32_t period;
} kw_timer_t;
void kw_timer_init(kw_timer_t *t, void (*cb)(void *), void *arg);
/* delay: ticks until first expiry. period: 0 = one-shot. ISR-safe. */
int kw_timer_start(kw_timer_t *t, uint32_t delay, uint32_t period);
int kw_timer_stop(kw_timer_t *t);

#ifdef __cplusplus
}
#endif
#endif /* KW_H */
