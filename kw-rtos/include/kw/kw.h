/* kw-rtos: SMP preemptive round-robin RTOS kernel. Public API.
 *
 * Contexts named in the comments below:
 *   thread     a thread, with interrupts enabled and no spinlock held
 *   interrupt  an interrupt handler, or a thread with interrupts masked (kw_irq_lock(), kw_spin_lock())
 *   boot       between kw_kernel_init() and kw_kernel_start(), on the boot core
 *   any        all of them
 * A call that may block takes a timeout: a number of ticks, KW_FOREVER, or KW_NO_WAIT for an attempt that never
 * blocks. Where blocking is not allowed such a call still does what is possible at once; where it would have to
 * wait it returns KW_EISR (or NULL, if it returns a pointer) and has changed nothing. "Interrupt with KW_NO_WAIT"
 * marks the calls for which that is useful.
 * A semaphore, event flags object, queue, stack or message queue may be destroyed, or its memory used for something
 * else, as soon as a call has returned with what it waited for, even if the call that gave it is still on its way back
 * on another core. No other call may use the object then or later. So it may live on the stack of the waiting thread. */
#ifndef KW_H
#define KW_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>           /* KW_OK, KW_E...: the result codes */

#ifdef __cplusplus
extern "C" {
#endif

/* ---- time -------------------------------------------------------------- */
/* A point in time or a duration in ticks (KW_CFG_TICK_HZ per second). Does not wrap. */
typedef uint64_t kw_tick_t;
/* Timeouts: try only; wait without limit. */
#define KW_NO_WAIT  0u
#define KW_FOREVER  0xFFFFFFFFu
/* Milliseconds as a timeout in ticks, rounded up. */
#define KW_MS(ms)   ((uint32_t)(((uint64_t)(ms) * KW_CFG_TICK_HZ + 999u) / 1000u))

/* ---- priorities / affinity --------------------------------------------- */
/* A smaller number is more urgent. */
#define KW_PRIO_HIGHEST 0
#define KW_PRIO_LOWEST  (KW_CFG_PRIO_LEVELS - 1)
/* Affinity: one bit per core a thread may run on. All cores; core n alone. */
#define KW_AFFINITY_ANY 0xFFFFFFFFu
#define KW_CORE(n)      (1u << (n))

/* ---- intrusive list ---------------------------------------------------- */
/* Link of a circular list, and the list itself. Kernel use, like every member of the types below that has no
 * other description: applications provide the memory and use the functions. */
typedef struct kw_node {
    struct kw_node *next, *prev;
} kw_node_t;
typedef kw_node_t kw_list_t;

/* An entry of the kernel's list of deadlines. Kernel use. */
struct kw_timeout {
    kw_node_t node;
    kw_tick_t deadline;
    uint8_t active;
    uint8_t kind;
};

struct kw_mutex;

/* ---- thread ------------------------------------------------------------ */
/* Control block of a thread. The memory belongs to the thread from kw_thread_create() until kw_thread_join() has
 * returned KW_OK. */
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
    uint8_t abort_req;           /* kw_thread_scan_range() asks it to end as soon as it owns no mutex */
    uint16_t mutexes;            /* mutexes it owns, contended or not */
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

/* Bytes of a copy of a thread's name, the final 0 included. A longer name is cut. All kernel calls that report a
 * name copy it: the string itself may lie in a module that is unloaded meanwhile. */
#define KW_THREAD_NAME_LEN 16
/* A copy of what the kernel knows about a thread: kw_thread_get_info(), kw_thread_list(). */
typedef struct kw_thread_info {
    const kw_thread_t *thread;   /* its address, as an identity: the thread may be gone later */
    char name[KW_THREAD_NAME_LEN];          /* a copy, cut to fit; "" for a thread without a name */
    uint8_t state;               /* enum kw_thread_state */
    uint8_t prio, base_prio;
    uint8_t cpu;                 /* core it runs on, else the last one (0xFF: none yet) */
    uint8_t suspend_pending;     /* suspend requested while blocked */
    uint32_t affinity;           /* bit mask of the cores it may use */
    uint32_t stack_size, stack_unused;      /* bytes; unused: never touched so far */
    uint32_t switches, migrations;          /* times scheduled in; times resumed on another core */
    kw_tick_t run_ticks;         /* ticks seen running */
    uint64_t run_us;             /* CPU time in microseconds, as of its last
                                  * context switch */
} kw_thread_info_t;

/* What a core does now: kw_core_get_info(). */
typedef struct kw_core_info {
    uint8_t online;              /* it has started scheduling */
    const kw_thread_t *current;  /* NULL when idle */
    char current_name[KW_THREAD_NAME_LEN];  /* a copy, cut to fit; "idle" when idle */
    uint32_t switches;           /* context switches performed on this core */
    uint32_t ready;              /* threads waiting in this core's run queue */
    kw_tick_t idle_ticks;        /* ticks spent in the idle thread */
} kw_core_info_t;

/* ---- kernel ------------------------------------------------------------ */
/* Call once on the boot core before every other kernel call. */
void kw_kernel_init(void);
/* Call on EVERY core (boot core and each secondary) after kw_kernel_init().
 * Starts scheduling on the calling core and never returns. No core schedules a thread before core 0 is here: the others wait
 * for it, so core 0 can create its threads in peace. */
void kw_kernel_start(void);

/* Ticks since boot. Takes no lock. Any context. */
kw_tick_t kw_tick_get(void);
/* Milliseconds since boot, in steps of a tick. Any context. */
uint64_t kw_uptime_ms(void);
/* Time since boot in microseconds. Resolution is what the port's clock
 * gives: a tick unless the board has a shared high-resolution clock. Any
 * context. */
uint64_t kw_time_us(void);
/* Tickless only: the board's alarm interrupt calls this. */
void kw_alarm_isr(void);
/* Tickless support, for ports that stop the periodic tick: ticks until the
 * earliest timeout (KW_FOREVER if none), and "n ticks have passed" (call on
 * the tick core instead of kw_tick_isr()). Timer callbacks that become due run
 * inside kw_tick_advance(). Any context. */
uint32_t kw_tick_next_timeout(void);
void kw_tick_advance(uint32_t n);
/* Spin for at least `usec` microseconds without giving up the CPU. A calibrated
 * loop: it may take longer. Any context. */
void kw_busy_wait(uint32_t usec);

/* ---- interrupts and spinlocks ------------------------------------------ */
/* Mask interrupts on the CALLING core only. Does not exclude other cores:
 * use a spinlock for data shared across cores. kw_irq_lock() returns the state
 * before, which goes to the matching kw_irq_unlock(). Pairs nest. A thread that
 * was made ready meanwhile runs at the outermost unlock. Any context. */
uint32_t kw_irq_lock(void);
void kw_irq_unlock(uint32_t key);
/* Non-zero in an interrupt handler, 0 in a thread, masked or not. Any
 * context. */
int kw_is_in_isr(void);
/* Spinlock: masks local interrupts and excludes other cores. Hold it only
 * for a few instructions; a call that would block returns KW_EISR meanwhile.
 * A zeroed object is an open lock. Not recursive. kw_spin_lock() returns the
 * key for the matching kw_spin_unlock(). Any context. */
typedef struct kw_spinlock { uint32_t locked; } kw_spinlock_t;
uint32_t kw_spin_lock(kw_spinlock_t *l);
void kw_spin_unlock(kw_spinlock_t *l, uint32_t key);
/* Scheduler lock: the calling thread is not preempted on its core until the
 * matching unlock (nestable). Interrupts stay enabled; other cores keep
 * scheduling. A thread that blocks gives its core away all the same. Thread
 * context; no effect in an interrupt handler. */
void kw_sched_lock(void);
void kw_sched_unlock(void);
/* Tick interrupt entry; the port calls this on every core. */
void kw_tick_isr(void);
/* Inter-processor interrupt entry; the architecture calls this on the core that was asked. */
void kw_ipi_isr(void);
/* Bit mask of cores that have started scheduling. Any context. */
uint32_t kw_cores_online(void);
/* What core number `core` does now. KW_OK, or KW_EINVAL for a core that does
 * not exist. Any context. */
int kw_core_get_info(uint32_t core, kw_core_info_t *info);
/* Cross-core call: run fn(arg) once on every online core in core_mask, with
 * interrupts masked (interrupt context on the other cores), and return when
 * all of them are done. Cores that are not online are left out. fn must be
 * short and may use only what an interrupt handler may. One call at a time:
 * a second caller waits. KW_OK; KW_EINVAL without fn or when no core of
 * core_mask is online; KW_EISR. Thread context, interrupts enabled. */
int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg);
/* Fatal error hook. The weak default stops the calling core with interrupts
 * masked; an application may define its own, for a report and a reset. code:
 *   1  the stack of `thread` has overflowed
 *   2  kernel misuse: `thread` ends while others wait for a mutex it holds; or,
 *      with KW_CFG_LOCK_DEBUG and `thread` NULL, a broken lock discipline
 *   3  kw_heap_free() of something that is not an allocated block
 *   4  a CPU fault that kw_fault_hook() did not resolve (kw/kw_fault.h has the
 *      record)
 *   5  the chip lacks what the image was built for: atomic operations between
 *      cores, an MPU, or the core that takes the ticks or the device interrupts
 *   6  the start does not fit the image: no information block although
 *      KW_CFG_BOOT_REQUIRE_INFO asks for one, one that names more cores than the
 *      devicetree or a CPU clock other than KW_CFG_CPU_HZ (kw/boot.h), or the
 *      clock hook of the board has failed (kw/board_clock.h)
 * thread: the thread concerned, or NULL. Any context; the kernel lock may be
 * held, so it must not call the kernel. */
void kw_fatal_hook(int code, kw_thread_t *thread);

/* ---- threads ----------------------------------------------------------- */
/* Create a thread that runs entry(arg) and ends when that returns. It is ready
 * at once. name: kept as a pointer, may be NULL. stack: word-aligned buffer of
 * stack_size bytes, at least 128. prio: 0 = highest. affinity: bit mask of
 * allowed cores, or KW_AFFINITY_ANY. KW_OK or KW_EINVAL. Any context; the time
 * it takes grows with the stack, which is filled with a pattern. */
int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *),
                     void *arg, void *stack, uint32_t stack_size, uint8_t prio,
                     uint32_t affinity);
/* The calling thread; in an interrupt handler the one it has interrupted. Any
 * context. */
kw_thread_t *kw_thread_self(void);
/* Let the other ready threads of the same priority run first. Thread context;
 * no effect in an interrupt handler. */
void kw_thread_yield(void);
/* Block the caller for `ticks` ticks (0: only yield), or until the tick
 * `deadline` (in the past: return at once). KW_OK, also when
 * kw_thread_wakeup() ended it early, or KW_EISR. Thread context. */
int kw_thread_sleep(uint32_t ticks);
int kw_thread_sleep_until(kw_tick_t deadline);
/* End the calling thread. It must not hold a mutex that others wait for
 * (kw_fatal_hook(2)). Does not return. Thread context. */
void kw_thread_exit(void);
/* Change the priority set by the application. While the thread has inherited a
 * more urgent one from the waiters of a mutex, it keeps that. KW_OK, or
 * KW_EINVAL for no thread or no such level. Any context. */
int kw_thread_set_priority(kw_thread_t *t, uint8_t prio);
/* Stop a thread from running until kw_thread_resume(). t == NULL: the
 * caller (thread context). A blocked thread keeps waiting and is parked when it
 * wakes up. Do not suspend a thread that holds a mutex. KW_OK, KW_EINVAL for a
 * thread that has ended, KW_EISR for the caller of an interrupt handler. Any
 * context for other threads. */
int kw_thread_suspend(kw_thread_t *t);
/* Undo kw_thread_suspend(); no effect on a thread that is not suspended. KW_OK
 * or KW_EINVAL. Any context. */
int kw_thread_resume(kw_thread_t *t);
/* Terminate another thread (or the caller), whatever it does: a wait it is in,
 * or about to begin, ends with it. Mutexes it holds are NOT released. A thread
 * on another core still runs for a moment: follow with kw_thread_join() before
 * reusing its stack. KW_OK, also if it had ended before; KW_EINVAL. Any
 * context. */
int kw_thread_abort(kw_thread_t *t);
/* End a kw_thread_sleep() early; no effect on a thread that does not sleep.
 * KW_OK or KW_EINVAL. Any context. */
int kw_thread_wakeup(kw_thread_t *t);
/* One pointer per thread for the application, NULL in a new thread. Any
 * context. */
void kw_thread_set_data(kw_thread_t *t, void *data);
void *kw_thread_get_data(const kw_thread_t *t);
/* Direct notification: every thread has 32 private notification bits, so
 * an ISR or another thread can signal it without a semaphore or event
 * object. kw_thread_notify() sets bits: KW_OK or KW_EINVAL, any context. The
 * owner waits for any of `mask`; the bits it receives are returned in *out
 * (may be NULL) and cleared: KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EINVAL for an
 * empty mask, KW_EISR. Thread context. */
int kw_thread_notify(kw_thread_t *t, uint32_t bits);
int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out);
/* Wait until a thread has ended and its stack and control block can be reused.
 * KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR; KW_EINVAL for the caller itself and
 * for a thread that was never created. Thread context. */
int kw_thread_join(kw_thread_t *t, uint32_t timeout);
/* Core migration: change the set of cores a thread may run on. Takes effect
 * immediately: a thread running on a core that is no longer allowed is moved
 * off it. When a thread changes its own affinity (t == NULL), the call returns
 * on an allowed core. KW_OK, KW_EINVAL if no core of this chip is allowed,
 * KW_EISR for the caller of an interrupt handler. Any context for other
 * threads. */
int kw_thread_set_affinity(kw_thread_t *t, uint32_t affinity);
/* The cores a thread may run on; 0 for NULL. Any context. */
uint32_t kw_thread_get_affinity(const kw_thread_t *t);
/* Pin a thread to one core (t == NULL: the caller). Otherwise like
 * kw_thread_set_affinity(). */
int kw_thread_migrate(kw_thread_t *t, uint32_t core);
/* enum kw_thread_state; KW_THREAD_INACTIVE for NULL. Any context. */
int kw_thread_state(const kw_thread_t *t);
/* Fill *info. KW_OK or KW_EINVAL. Any context; the search for the unused part
 * of the stack takes time in proportion to it. */
int kw_thread_get_info(const kw_thread_t *t, kw_thread_info_t *info);
/* Snapshot of all live threads, at most `max`; returns the number written to
 * buf. Threads may end meanwhile: the fields are read in one moment, and then
 * the unused part of each stack in short steps, for a thread that has ended as
 * far as it was counted. Thread context. */
uint32_t kw_thread_list(kw_thread_info_t *buf, uint32_t max);
/* Bytes of the stack that were never touched (high-water mark). Any context. */
uint32_t kw_thread_stack_unused(const kw_thread_t *t);
/* Core the caller is running on right now (may change immediately after). Any
 * context. */
uint32_t kw_core_id(void);

/* ---- semaphore --------------------------------------------------------- */
/* A count of tokens between 0 and a maximum. */
typedef struct kw_sem {
    kw_list_t waitq, pollq;
    uint32_t count, max;
    uint32_t nwait;              /* threads waiting or polling: when 0, give
                                  * and take do not need the kernel lock */
    kw_spinlock_t lock;          /* protects this object's own state */
} kw_sem_t;
/* Start with `initial` tokens. max: 0 means no limit. Any context, while nobody
 * uses the object; the same holds for every other ..._init(). */
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max);
/* Take a token, waiting for one if there is none. KW_OK, KW_ETIMEOUT,
 * KW_EAGAIN, KW_EISR. Thread; interrupt with KW_NO_WAIT. */
int kw_sem_take(kw_sem_t *s, uint32_t timeout);
/* Hand a token to the most urgent blocked taker, or add it to the count.
 * KW_OK, or KW_EAGAIN if the count is at its maximum and nobody is blocked. Any
 * context. */
int kw_sem_give(kw_sem_t *s);

/* ---- mutex (recursive, priority inheritance) --------------------------- */
/* While others wait, the owner runs with the priority of the most urgent of
 * them. Unlock hands the mutex to that one. */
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
/* Lock; the owner may lock again and then has to unlock as often. KW_OK,
 * KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread context; not in an interrupt handler,
 * not even with KW_NO_WAIT. */
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout);
/* KW_OK, KW_EPERM if the caller is not the owner, KW_EISR in an interrupt
 * handler. Thread context. */
int kw_mutex_unlock(kw_mutex_t *m);
/* 1 if no thread owns the mutex or waits for it, else 0. A thread that was
 * handed the mutex and has not run since owns it. For whoever has made sure that
 * nobody new comes and wants to know when the last one has left; a caller of
 * kw_mutex_lock() whose time is up may still be on its way out. Any context. */
int kw_mutex_idle(kw_mutex_t *m);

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
/* Lock together with other readers, or alone. KW_OK, KW_ETIMEOUT, KW_EAGAIN,
 * KW_EISR. Thread context; not in an interrupt handler. */
int kw_rwlock_read_lock(kw_rwlock_t *l, uint32_t timeout);
int kw_rwlock_write_lock(kw_rwlock_t *l, uint32_t timeout);
/* Undo either. KW_OK, KW_EPERM if the caller cannot hold the lock (somebody
 * else writes, or nobody holds it), KW_EISR in an interrupt handler. Thread
 * context. */
int kw_rwlock_unlock(kw_rwlock_t *l);

/* ---- condition variable ------------------------------------------------ */
/* Lets threads wait for a change of data that a mutex protects. */
typedef struct kw_cond {
    kw_list_t waitq;
    uint32_t nwait;              /* threads waiting: when 0, a signal has nothing to do */
} kw_cond_t;
void kw_cond_init(kw_cond_t *c);
/* Atomically release m, however often it is locked, and wait; m is held again
 * on return, as often as before, also after a timeout. KW_OK, KW_ETIMEOUT;
 * KW_EPERM if the caller does not own m, KW_EAGAIN with KW_NO_WAIT, KW_EISR: m
 * was not released. Thread context. */
int kw_cond_wait(kw_cond_t *c, kw_mutex_t *m, uint32_t timeout);
/* Wake the most urgent waiter, or all of them. Always KW_OK. Any context. */
int kw_cond_signal(kw_cond_t *c);
int kw_cond_broadcast(kw_cond_t *c);

/* ---- event flags ------------------------------------------------------- */
/* 32 bits that threads can wait for. Options of kw_evt_wait(), combined with |: */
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
/* Set or clear bits. kw_evt_set() wakes every waiter that is satisfied now; the
 * bits that waiters with KW_EVT_CLEAR received are cleared after all of them
 * have looked. Always KW_OK. Any context. */
int kw_evt_set(kw_evt_t *e, uint32_t bits);
int kw_evt_clear(kw_evt_t *e, uint32_t bits);
/* Wait for `bits` as `opt` says. *out (may be NULL): those of them that were
 * set. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR, KW_EINVAL for no bits. Thread;
 * interrupt with KW_NO_WAIT. */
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
/* buf: room for `cap` items of item_size bytes each. */
void kw_msgq_init(kw_msgq_t *q, void *buf, uint32_t item_size, uint32_t cap);
/* Copy an item in, waiting while the queue is full, or the oldest one out,
 * waiting while it is empty. The copy is made with interrupts masked: keep items
 * small. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread; interrupt with
 * KW_NO_WAIT. */
int kw_msgq_send(kw_msgq_t *q, const void *item, uint32_t timeout);
int kw_msgq_recv(kw_msgq_t *q, void *item, uint32_t timeout);
/* Items in the queue. Any context. */
uint32_t kw_msgq_count(kw_msgq_t *q);
/* Bytes of an item, as given to kw_msgq_init(). Any context. */
static inline uint32_t kw_msgq_item_size(const kw_msgq_t *q) { return q->item; }
/* Copy the oldest item and leave it there. KW_OK or KW_EAGAIN. Any context. */
int kw_msgq_peek(kw_msgq_t *q, void *item);
/* Drop all items; blocked senders return KW_EAGAIN. Any context. */
void kw_msgq_purge(kw_msgq_t *q);

/* ---- fixed-block memory pool ------------------------------------------- */
/* Blocks of one size, taken and given back in constant time. */
typedef struct kw_pool {
    void *free;
    uint32_t blk, nfree;         /* bytes per block; blocks that are free now */
    kw_spinlock_t lock;          /* own lock: never the kernel lock */
} kw_pool_t;
/* mem: nblk * blk_size bytes, pointer-aligned. blk_size: a multiple of
 * sizeof(void *), not 0. KW_OK or KW_EINVAL. */
int kw_pool_init(kw_pool_t *p, void *mem, uint32_t blk_size, uint32_t nblk);
/* A block, or NULL if none is free. Never blocks. Any context. */
void *kw_pool_alloc(kw_pool_t *p);
/* Give a block of this pool back; NULL does nothing. Any context. */
void kw_pool_free(kw_pool_t *p, void *blk);

/* ---- software timer (callback runs in tick ISR context) ---------------- */
/* Calls a function once or periodically, or only counts. */
typedef struct kw_timer {
    struct kw_timeout to;
    kw_list_t waitq;
    uint32_t status;             /* expirations since last status read */
    void (*cb)(void *);
    void *arg;
    uint32_t period;
} kw_timer_t;
/* cb(arg) is called at every expiry, in an interrupt handler and without a lock;
 * it may use the timer itself. NULL: no call. */
void kw_timer_init(kw_timer_t *t, void (*cb)(void *), void *arg);
/* delay: ticks until first expiry (0 counts as 1). period: ticks between later
 * ones, 0 = one-shot. A running timer starts anew. KW_OK or KW_EINVAL. Any
 * context. */
int kw_timer_start(kw_timer_t *t, uint32_t delay, uint32_t period);
/* No expiry after the return, but a callback that has begun on another core may
 * still run. Wakes the threads in kw_timer_status_sync(). KW_OK or KW_EINVAL.
 * Any context. */
int kw_timer_stop(kw_timer_t *t);
/* Expirations since the last call (resets the count). Any context. */
uint32_t kw_timer_status_get(kw_timer_t *t);
/* Block until the timer expires at least once (or is stopped); returns the
 * expiration count and resets it. Of several waiters the most urgent gets the
 * count, the others 0. Returns at once if the count is not 0, if the timer does
 * not run, and where blocking is not allowed. Thread context. */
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
/* Add an item at the end or at the front. It must not be in a queue already.
 * Any context. */
void kw_queue_append(kw_queue_t *q, void *item);
void kw_queue_prepend(kw_queue_t *q, void *item);
/* Take the first item, waiting while there is none. NULL: none in time, or
 * blocking is not allowed here. Thread; interrupt with KW_NO_WAIT. */
void *kw_queue_get(kw_queue_t *q, uint32_t timeout);
/* The first item, which stays in the queue, or NULL. Any context. */
void *kw_queue_peek(kw_queue_t *q);
/* Take a given item out, wherever it is. KW_OK, or KW_EINVAL if it is not in the
 * queue. The search masks interrupts. Any context. */
int kw_queue_remove(kw_queue_t *q, void *item);
/* Non-zero if there is no item. Any context. */
int kw_queue_is_empty(kw_queue_t *q);
/* The same object under the names for one order: first in, first out; last in,
 * first out. */
typedef kw_queue_t kw_fifo_t;
typedef kw_queue_t kw_lifo_t;
#define kw_fifo_init(f)        kw_queue_init(f)
#define kw_fifo_put(f, item)   kw_queue_append(f, item)
#define kw_fifo_get(f, to)     kw_queue_get(f, to)
#define kw_lifo_init(l)        kw_queue_init(l)
#define kw_lifo_put(l, item)   kw_queue_prepend(l, item)
#define kw_lifo_get(l, to)     kw_queue_get(l, to)

/* ---- stack (LIFO of word-sized values, bounded) ------------------------ */
/* Last in, first out; a blocked thread gets the next value directly. */
typedef struct kw_stack {
    kw_list_t waitq;
    uintptr_t *base;
    uint32_t cap, top;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_stack_t;
/* buf: room for `cap` values. */
void kw_stack_init(kw_stack_t *s, uintptr_t *buf, uint32_t cap);
/* KW_OK, or KW_ENOMEM if it is full. Any context. */
int kw_stack_push(kw_stack_t *s, uintptr_t value);
/* The newest value in *value, waiting while there is none. KW_OK, KW_ETIMEOUT,
 * KW_EAGAIN, KW_EISR. Thread; interrupt with KW_NO_WAIT. */
int kw_stack_pop(kw_stack_t *s, uintptr_t *value, uint32_t timeout);

/* ---- pipe (byte stream) ------------------------------------------------ */
/* Bytes in order through a ring buffer; message borders are not kept. */
typedef struct kw_pipe {
    kw_list_t rq, wq;
    uint8_t *buf;
    uint32_t size, count, head, tail;
    kw_spinlock_t lock;          /* protects this object's own state */
    uint32_t nwait;              /* threads waiting or polling here */
} kw_pipe_t;
/* buf: `size` bytes. */
void kw_pipe_init(kw_pipe_t *p, void *buf, uint32_t size);
/* Writes all `len` bytes, blocking while the pipe is full. Returns the
 * number of bytes written, less than len only when the time was up or blocking
 * is not allowed, or KW_ETIMEOUT (KW_EAGAIN with KW_NO_WAIT) if none could be
 * written. Thread; interrupt with KW_NO_WAIT. */
int kw_pipe_write(kw_pipe_t *p, const void *data, uint32_t len, uint32_t timeout);
/* Blocks until at least one byte is available; returns bytes read (<= len),
 * or KW_ETIMEOUT (KW_EAGAIN with KW_NO_WAIT), KW_ETIMEOUT also where blocking is
 * not allowed. Thread; interrupt with KW_NO_WAIT. */
int kw_pipe_read(kw_pipe_t *p, void *data, uint32_t len, uint32_t timeout);

/* ---- mailbox (synchronous, variable-size, addressed) ------------------- */
/* Where senders and receivers meet. It stores no message. */
typedef struct kw_mbox {
    kw_list_t txq, rxq;
} kw_mbox_t;
/* One side's view of a message. It belongs to the kernel during the call. */
typedef struct kw_mbox_msg {
    void *data;          /* put: data to send.   get: receive buffer */
    uint32_t size;       /* put: bytes to send.  get: buffer size in, bytes received out */
    uint32_t info;       /* application word carried with the message */
    kw_thread_t *peer;   /* put: receiver wanted (NULL = any).
                          * get: sender wanted (NULL = any); actual sender out */
} kw_mbox_msg_t;
void kw_mbox_init(kw_mbox_t *mb);
/* Returns once a receiver has taken the message (rendezvous). On return
 * msg->size is the number of bytes the receiver accepted. KW_OK, KW_ETIMEOUT,
 * KW_EAGAIN, KW_EISR. Thread context; not in an interrupt handler. */
int kw_mbox_put(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout);
/* Receives into msg->data. Results and context as above. */
int kw_mbox_get(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout);

/* ---- poll: wait for any of several objects ----------------------------- */
/* Kinds of objects: ready with a token, with an item, with a bit of interest set, with an item, when raised. */
enum { KW_POLL_SEM = 1, KW_POLL_MSGQ, KW_POLL_EVT, KW_POLL_QUEUE, KW_POLL_SIGNAL };
/* A flag with a value that exists only to be polled. */
typedef struct kw_poll_signal {
    kw_list_t pollq;
    uint32_t signaled;   /* not 0 from raise to reset */
    int result;          /* the value of the last raise */
} kw_poll_signal_t;
/* One object to wait for. It belongs to the kernel during kw_poll(). */
typedef struct kw_poll_event {
    kw_node_t node;
    kw_thread_t *poller; /* kernel use */
    void *obj;
    uint32_t arg;        /* KW_POLL_EVT: bits of interest (any) */
    uint8_t type;
    uint8_t ready;       /* out: the object can be taken without blocking */
} kw_poll_event_t;
/* type: KW_POLL_...; obj: the object; arg: see the member. Any context. */
void kw_poll_event_init(kw_poll_event_t *ev, uint8_t type, void *obj, uint32_t arg);
/* Wait until at least one of the n events is ready; their `ready` members say
 * which. Does not consume anything: take from the ready objects with KW_NO_WAIT
 * afterwards. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR, KW_EINVAL. Thread;
 * interrupt with KW_NO_WAIT. */
int kw_poll(kw_poll_event_t *ev, uint32_t n, uint32_t timeout);
void kw_poll_signal_init(kw_poll_signal_t *s);
/* Raise the signal with a value and wake its pollers (always KW_OK), or take it
 * down. Any context. */
int kw_poll_signal_raise(kw_poll_signal_t *s, int result);
void kw_poll_signal_reset(kw_poll_signal_t *s);

/* ---- ring buffer (lock-free, one producer + one consumer) -------------- */
/* Bytes between two parties on any cores that never wait for each other. */
typedef struct kw_ring {
    uint8_t *buf;
    uint32_t size;       /* power of two */
    uint32_t head, tail; /* bytes ever put in and taken out: written by one side each */
} kw_ring_t;
/* buf: `size` bytes, a power of two. KW_OK or KW_EINVAL. */
int kw_ring_init(kw_ring_t *r, void *buf, uint32_t size);
/* Copy in or out as many of `len` bytes as possible; returns how many. One
 * producer calls kw_ring_put(), one consumer kw_ring_get(). Any context. */
uint32_t kw_ring_put(kw_ring_t *r, const void *data, uint32_t len);
uint32_t kw_ring_get(kw_ring_t *r, void *data, uint32_t len);
/* Bytes in the buffer now. Any context. */
uint32_t kw_ring_used(const kw_ring_t *r);
/* The consumer's way without a copy: hand the bytes in place to a FIFO or a DMA
 * channel, then drop what it has taken.
 * kw_ring_span() returns the address of the oldest byte and sets *len to the
 * number of bytes that follow each other in memory from there: 0 if the ring is
 * empty, fewer than kw_ring_used() where the contents go round the end of the
 * buffer. They stay valid until the consumer drops them.
 * kw_ring_skip() drops the `len` oldest bytes, or all if there are fewer, and
 * returns how many. Consumer only, as kw_ring_get(). Any context. */
const void *kw_ring_span(const kw_ring_t *r, uint32_t *len);
uint32_t kw_ring_skip(kw_ring_t *r, uint32_t len);

/* ---- heap (variable-size blocks) --------------------------------------- */
/* Blocks of any size out of one memory area, aligned to 8 bytes, with 8 bytes
 * of administration each. */
typedef struct kw_heap {
    kw_list_t waitq;
    void *free_list;
    uint32_t free_bytes;         /* bytes that are free now, administration included */
    uint32_t nwait;              /* threads waiting for memory */
    kw_spinlock_t lock;          /* own lock for the block lists */
} kw_heap_t;
/* mem: `size` bytes. KW_OK, or KW_EINVAL if that is too small for a block. */
int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size);
/* Blocks while memory is short. NULL on failure. Searches under the heap's own
 * lock (not the kernel lock), with local interrupts masked, for a time
 * proportional to fragmentation. Thread; interrupt with KW_NO_WAIT. */
void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout);
/* Give a block back; NULL does nothing. Something that is not an allocated block
 * ends in kw_fatal_hook(3). Time as for kw_heap_alloc(). Any context. */
void kw_heap_free(kw_heap_t *h, void *ptr);

#if KW_CFG_MODULES
/* ---- for the module loader: clean up a memory range [lo, hi) ----------- */
/* Number of threads that still have to do with the range:
 *   - those whose control block or stack lies in it, until they are both dead
 *     and off their core;
 *   - other threads inside a blocking call on an object in it: still waiting,
 *     or woken (or timed out) and not yet back from the kernel's last access to
 *     the object.
 * flags bit 0: end those of the first kind, never the caller. A thread that owns
 * a mutex, contended or not, is not ended before it has released it, and one
 * that runs on another core a moment later. So repeat the call every tick until
 * it returns 0. The other bits are 0.
 * Not seen: a thread that owns a mutex or a read-write lock of the range, or
 * that calls an object of the range without waiting. Thread context. */
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags);
/* On return no timer whose object or callback lies in the range is armed, and no
 * callback of the range runs on any core. Returns the number of timers stopped.
 * Threads that waited for one of them in kw_timer_status_sync() are woken and do
 * not touch it again. Thread context; spins while timer callbacks run on other
 * cores. */
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_H */
