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
#define KW_EBUSY    (-7)   /* object is in use */
#define KW_EEXIST   (-8)   /* already exists */
#define KW_ENOEXEC  (-9)   /* not a valid module image */
#define KW_EVERSION (-10)  /* module built for a different kernel image */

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
    uint8_t rq;                  /* core whose run queue holds it while ready */
    uint8_t notify_wait;         /* blocked in kw_thread_notify_wait() */
    uint32_t *wait_counter;      /* waiter count to drop if it is aborted */
    uint64_t run_cycles;         /* CPU time, in port cycle units */
    uint32_t notify_bits;        /* pending direct notifications */
    uint8_t sched_lock;          /* kw_sched_lock() nesting */
    void *user_data;             /* kw_thread_set_data() */
    void *poll_ev;               /* events registered by kw_poll() */
    uint32_t poll_n;
    kw_list_t joinq;             /* threads waiting in kw_thread_join() */
    kw_node_t all_node;          /* link in the list of all threads */
    uint32_t switches;           /* times scheduled in */
    uint32_t migrations;         /* times resumed on a different core */
    uint32_t run_ticks;          /* ticks observed running (coarse CPU time) */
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
    uint64_t run_us;             /* CPU time in microseconds, as of its last
                                  * context switch */
} kw_thread_info_t;

typedef struct kw_core_info {
    uint8_t online;
    const kw_thread_t *current;  /* NULL when idle */
    const char *current_name;
    uint32_t switches;           /* context switches performed on this core */
    uint32_t ready;              /* threads waiting in this core's run queue */
    kw_tick_t idle_ticks;        /* ticks spent in the idle thread */
} kw_core_info_t;

/* ---- kernel ------------------------------------------------------------ */
/* Call once on the boot core before anything else. */
void kw_kernel_init(void);
/* Call on EVERY core (boot core and each secondary) after kw_kernel_init().
 * Starts scheduling on the calling core. Never returns. */
void kw_kernel_start(void);

kw_tick_t kw_tick_get(void);
uint64_t kw_uptime_ms(void);
/* Time since boot in microseconds. Resolution is what the port's clock
 * gives: a tick unless the board has a shared high-resolution clock. */
uint64_t kw_time_us(void);
/* Tickless only: the board's alarm interrupt calls this. */
void kw_alarm_isr(void);
/* Tickless support, for ports that stop the periodic tick: ticks until the
 * earliest timeout (KW_FOREVER if none), and "n ticks have passed" (call on
 * the tick core instead of kw_tick_isr()). */
uint32_t kw_tick_next_timeout(void);
void kw_tick_advance(uint32_t n);
/* Busy-wait without giving up the CPU. Approximate (calibrated loop). */
void kw_busy_wait(uint32_t usec);

/* ---- interrupts and spinlocks ------------------------------------------ */
/* Mask interrupts on the CALLING core only. Does not exclude other cores:
 * use a spinlock for data shared across cores. */
uint32_t kw_irq_lock(void);
void kw_irq_unlock(uint32_t key);
int kw_is_in_isr(void);
/* Spinlock: masks local interrupts and excludes other cores. Hold it only
 * for a few instructions; never block while holding it. */
typedef struct kw_spinlock { uint32_t locked; } kw_spinlock_t;
uint32_t kw_spin_lock(kw_spinlock_t *l);
void kw_spin_unlock(kw_spinlock_t *l, uint32_t key);
/* Scheduler lock: the calling thread is not preempted on its core until the
 * matching unlock (nestable). Interrupts stay enabled; other cores keep
 * scheduling. */
void kw_sched_lock(void);
void kw_sched_unlock(void);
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
/* Terminate another thread (or the caller). Mutexes it holds are NOT
 * released. Follow with kw_thread_join() before reusing its stack. ISR-safe. */
int kw_thread_abort(kw_thread_t *t);
/* End a kw_thread_sleep() early. ISR-safe. */
int kw_thread_wakeup(kw_thread_t *t);
void kw_thread_set_data(kw_thread_t *t, void *data);
void *kw_thread_get_data(const kw_thread_t *t);
/* Direct notification: every thread has 32 private notification bits, so
 * an ISR or another thread can signal it without a semaphore or event
 * object. kw_thread_notify() sets bits (ISR-safe). The owner waits for any
 * of `mask`; the bits it receives are returned in *out and cleared. */
int kw_thread_notify(kw_thread_t *t, uint32_t bits);
int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out);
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
    kw_list_t waitq, pollq;
    uint32_t count, max;
    uint32_t nwait;              /* threads waiting or polling: when 0, give
                                  * and take do not need the kernel lock */
} kw_sem_t;
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max);
int kw_sem_take(kw_sem_t *s, uint32_t timeout);
int kw_sem_give(kw_sem_t *s);                 /* ISR-safe */

/* ---- mutex (recursive, priority inheritance) --------------------------- */
typedef struct kw_mutex {
    kw_list_t waitq;
    kw_thread_t *owner;
    uint32_t nest;
    struct kw_mutex *next_owned;  /* owner's list of mutexes with waiters */
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
    uint8_t linked;              /* on the owner's list */
} kw_mutex_t;
void kw_mutex_init(kw_mutex_t *m);
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout);
int kw_mutex_unlock(kw_mutex_t *m);

/* ---- read-write lock --------------------------------------------------- */
/* Many readers or one writer. Waiting writers go first, so a stream of
 * readers cannot starve them. Not recursive; no priority inheritance. */
typedef struct kw_rwlock {
    kw_list_t rq, wq;
    uint32_t readers;
    kw_thread_t *writer;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_rwlock_t;
void kw_rwlock_init(kw_rwlock_t *l);
int kw_rwlock_read_lock(kw_rwlock_t *l, uint32_t timeout);
int kw_rwlock_write_lock(kw_rwlock_t *l, uint32_t timeout);
int kw_rwlock_unlock(kw_rwlock_t *l);

/* ---- condition variable ------------------------------------------------ */
typedef struct kw_cond {
    kw_list_t waitq;
    uint32_t nwait;
} kw_cond_t;
void kw_cond_init(kw_cond_t *c);
/* Atomically release m and wait; m is held again on return (also after a
 * timeout). The caller must own m. */
int kw_cond_wait(kw_cond_t *c, kw_mutex_t *m, uint32_t timeout);
int kw_cond_signal(kw_cond_t *c);               /* wake one; ISR-safe */
int kw_cond_broadcast(kw_cond_t *c);            /* wake all; ISR-safe */

/* ---- event flags ------------------------------------------------------- */
#define KW_EVT_ANY   0x00u   /* wake when any requested bit is set */
#define KW_EVT_ALL   0x01u   /* wake when all requested bits are set */
#define KW_EVT_CLEAR 0x02u   /* consume the bits that satisfied the wait */
typedef struct kw_evt {
    kw_list_t waitq, pollq;
    uint32_t bits;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_evt_t;
void kw_evt_init(kw_evt_t *e);
int kw_evt_set(kw_evt_t *e, uint32_t bits);   /* ISR-safe */
int kw_evt_clear(kw_evt_t *e, uint32_t bits); /* ISR-safe */
int kw_evt_wait(kw_evt_t *e, uint32_t bits, uint8_t opt, uint32_t timeout,
                uint32_t *out);

/* ---- message queue (fixed-size items, copied) -------------------------- */
typedef struct kw_msgq {
    kw_list_t rq, sq, pollq;
    uint8_t *buf;
    uint32_t item, cap, count, head, tail;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_msgq_t;
void kw_msgq_init(kw_msgq_t *q, void *buf, uint32_t item_size, uint32_t cap);
int kw_msgq_send(kw_msgq_t *q, const void *item, uint32_t timeout); /* ISR-safe with KW_NO_WAIT */
int kw_msgq_recv(kw_msgq_t *q, void *item, uint32_t timeout);       /* ISR-safe with KW_NO_WAIT */
uint32_t kw_msgq_count(kw_msgq_t *q);
int kw_msgq_peek(kw_msgq_t *q, void *item);     /* copy oldest, keep it */
void kw_msgq_purge(kw_msgq_t *q);   /* drop all; blocked senders get KW_EAGAIN */

/* ---- fixed-block memory pool ------------------------------------------- */
typedef struct kw_pool {
    void *free;
    uint32_t blk, nfree;
    kw_spinlock_t lock;          /* own lock: never the kernel lock */
} kw_pool_t;
/* blk_size >= sizeof(void*) and pointer-aligned. */
int kw_pool_init(kw_pool_t *p, void *mem, uint32_t blk_size, uint32_t nblk);
void *kw_pool_alloc(kw_pool_t *p);            /* ISR-safe, never blocks */
void kw_pool_free(kw_pool_t *p, void *blk);   /* ISR-safe */

/* ---- software timer (callback runs in tick ISR context) ---------------- */
typedef struct kw_timer {
    struct kw_timeout to;
    kw_list_t waitq;
    uint32_t status;             /* expirations since last status read */
    void (*cb)(void *);
    void *arg;
    uint32_t period;
} kw_timer_t;
void kw_timer_init(kw_timer_t *t, void (*cb)(void *), void *arg);
/* delay: ticks until first expiry. period: 0 = one-shot. ISR-safe. */
int kw_timer_start(kw_timer_t *t, uint32_t delay, uint32_t period);
int kw_timer_stop(kw_timer_t *t);
/* Expirations since the last call (resets the count). */
uint32_t kw_timer_status_get(kw_timer_t *t);
/* Block until the timer expires at least once (or is stopped); returns the
 * expiration count. cb may be NULL for timers used only this way. */
uint32_t kw_timer_status_sync(kw_timer_t *t);

/* ---- queue / FIFO / LIFO (pointer passing, unbounded) ------------------ */
/* Items are application buffers whose FIRST WORD is reserved for the kernel
 * (it links the items). Nothing is copied. */
typedef struct kw_queue {
    kw_list_t waitq, pollq;
    void *head, *tail;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_queue_t;
void kw_queue_init(kw_queue_t *q);
void kw_queue_append(kw_queue_t *q, void *item);    /* ISR-safe */
void kw_queue_prepend(kw_queue_t *q, void *item);   /* ISR-safe */
void *kw_queue_get(kw_queue_t *q, uint32_t timeout); /* NULL on timeout */
void *kw_queue_peek(kw_queue_t *q);
int kw_queue_remove(kw_queue_t *q, void *item);     /* KW_EINVAL if absent */
int kw_queue_is_empty(kw_queue_t *q);
typedef kw_queue_t kw_fifo_t;
typedef kw_queue_t kw_lifo_t;
#define kw_fifo_init(f)        kw_queue_init(f)
#define kw_fifo_put(f, item)   kw_queue_append(f, item)
#define kw_fifo_get(f, to)     kw_queue_get(f, to)
#define kw_lifo_init(l)        kw_queue_init(l)
#define kw_lifo_put(l, item)   kw_queue_prepend(l, item)
#define kw_lifo_get(l, to)     kw_queue_get(l, to)

/* ---- stack (LIFO of word-sized values, bounded) ------------------------ */
typedef struct kw_stack {
    kw_list_t waitq;
    uintptr_t *base;
    uint32_t cap, top;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_stack_t;
void kw_stack_init(kw_stack_t *s, uintptr_t *buf, uint32_t cap);
int kw_stack_push(kw_stack_t *s, uintptr_t value);  /* ISR-safe; KW_ENOMEM if full */
int kw_stack_pop(kw_stack_t *s, uintptr_t *value, uint32_t timeout);

/* ---- pipe (byte stream) ------------------------------------------------ */
typedef struct kw_pipe {
    kw_list_t rq, wq;
    uint8_t *buf;
    uint32_t size, count, head, tail;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_pipe_t;
void kw_pipe_init(kw_pipe_t *p, void *buf, uint32_t size);
/* Writes all `len` bytes, blocking while the pipe is full. Returns the
 * number of bytes written (less than len only on timeout), or a negative
 * error if none could be written. ISR-safe with KW_NO_WAIT. */
int kw_pipe_write(kw_pipe_t *p, const void *data, uint32_t len, uint32_t timeout);
/* Blocks until at least one byte is available; returns bytes read (<= len)
 * or a negative error. ISR-safe with KW_NO_WAIT. */
int kw_pipe_read(kw_pipe_t *p, void *data, uint32_t len, uint32_t timeout);

/* ---- mailbox (synchronous, variable-size, addressed) ------------------- */
typedef struct kw_mbox {
    kw_list_t txq, rxq;
} kw_mbox_t;
typedef struct kw_mbox_msg {
    void *data;          /* put: data to send.   get: receive buffer */
    uint32_t size;       /* put: bytes to send.  get: buffer size in, bytes received out */
    uint32_t info;       /* application word carried with the message */
    kw_thread_t *peer;   /* put: receiver wanted (NULL = any).
                          * get: sender wanted (NULL = any); actual sender out */
} kw_mbox_msg_t;
void kw_mbox_init(kw_mbox_t *mb);
/* Returns once a receiver has taken the message (rendezvous). On return
 * msg->size is the number of bytes the receiver accepted. Threads only. */
int kw_mbox_put(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout);
int kw_mbox_get(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout);

/* ---- poll: wait for any of several objects ----------------------------- */
enum { KW_POLL_SEM = 1, KW_POLL_MSGQ, KW_POLL_EVT, KW_POLL_QUEUE, KW_POLL_SIGNAL };
typedef struct kw_poll_signal {
    kw_list_t pollq;
    uint32_t signaled;
    int result;
} kw_poll_signal_t;
typedef struct kw_poll_event {
    kw_node_t node;
    kw_thread_t *poller; /* kernel use */
    void *obj;
    uint32_t arg;        /* KW_POLL_EVT: bits of interest (any) */
    uint8_t type;
    uint8_t ready;       /* out: the object can be taken without blocking */
} kw_poll_event_t;
void kw_poll_event_init(kw_poll_event_t *ev, uint8_t type, void *obj, uint32_t arg);
/* Wait until at least one event is ready. Does not consume anything: take
 * from the ready objects with KW_NO_WAIT afterwards. */
int kw_poll(kw_poll_event_t *ev, uint32_t n, uint32_t timeout);
void kw_poll_signal_init(kw_poll_signal_t *s);
int kw_poll_signal_raise(kw_poll_signal_t *s, int result);  /* ISR-safe */
void kw_poll_signal_reset(kw_poll_signal_t *s);

/* ---- ring buffer (lock-free, one producer + one consumer) -------------- */
typedef struct kw_ring {
    uint8_t *buf;
    uint32_t size;       /* power of two */
    uint32_t head, tail;
} kw_ring_t;
int kw_ring_init(kw_ring_t *r, void *buf, uint32_t size);
uint32_t kw_ring_put(kw_ring_t *r, const void *data, uint32_t len);
uint32_t kw_ring_get(kw_ring_t *r, void *data, uint32_t len);
uint32_t kw_ring_used(const kw_ring_t *r);

/* ---- heap (variable-size blocks) --------------------------------------- */
typedef struct kw_heap {
    kw_list_t waitq;
    void *free_list;
    uint32_t free_bytes;
    uint32_t nwait;
    kw_spinlock_t lock;          /* own lock for the block lists */
} kw_heap_t;
int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size);
/* Blocks while memory is short. NULL on failure. ISR-safe with KW_NO_WAIT.
 * Searches under the heap's own lock (not the kernel lock), with local
 * interrupts masked, for a time proportional to fragmentation. */
void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout);
void kw_heap_free(kw_heap_t *h, void *ptr);

#ifdef __cplusplus
}
#endif
#endif /* KW_H */
