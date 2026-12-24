/* kw-rtos kernel internals shared by kernel sources and ports. */
#ifndef KW_INTERNAL_H
#define KW_INTERNAL_H

#include "kw/kw.h"
#include "kw/kw_arch.h"

/* Port interface (see arch/<arch>/include/kw_arch_cpu.h):
 *   kw_key_t kw_arch_irq_save(void);
 *   void     kw_arch_irq_restore(kw_key_t key);
 *   uint32_t kw_arch_core_id(void);        valid with interrupts masked
 *   int      kw_arch_in_isr(void);
 *   void     kw_arch_pend_switch(void);    request context switch on this core
 *   void     kw_arch_ipi(uint32_t core);   interrupt `core`; its handler
 *                                          calls kw_ipi_isr()
 *   void     kw_arch_cpu_relax(void);
 *   void     kw_arch_idle(void);
 *   void     kw_arch_busy_wait(uint32_t usec);
 *   uint32_t kw_arch_cycles_local(void);   free-running, this core's own
 *   uint64_t kw_arch_cycles_to_us(uint64_t cycles);
 *   uint64_t kw_arch_time_us(void);        time since boot
 * and, with KW_CFG_TICKLESS:
 *   kw_tick_t kw_arch_clock_ticks(void);   ticks since boot, same on all cores
 *   void     kw_arch_alarm_set(kw_tick_t tick);  interrupt at that tick
 *                                          (KW_TICK_NEVER: none)
 *   void     kw_arch_clock_skip(uint32_t ticks); test hook
 *   void    *kw_arch_stack_init(kw_thread_t *t, void *stack_top);
 *   void     kw_arch_start(kw_thread_t *idle);   never returns
 * The port's switch handler saves the context and calls kw_sched_swap(). */

#define KW_ST_READY     KW_THREAD_READY
#define KW_ST_RUNNING   KW_THREAD_RUNNING
#define KW_ST_BLOCKED   KW_THREAD_BLOCKED
#define KW_ST_SUSPENDED KW_THREAD_SUSPENDED
#define KW_ST_DEAD      KW_THREAD_DEAD

/* Reasons carried by an inter-processor interrupt. */
#define KW_IPI_RESCHED 1u      /* run the scheduler on the target core */
#define KW_IPI_CALL    2u      /* run the pending cross-core call */
enum { KW_TO_THREAD = 0, KW_TO_TIMER };

#ifndef KW_ARCH_POLL
#define KW_ARCH_POLL() ((void)0)
#endif

#define KW_CPU_NONE    0xFFu
#define KW_TICK_NEVER  (~(kw_tick_t)0)
#define KW_PRIO_IDLE   KW_CFG_PRIO_LEVELS
#define KW_STACK_MAGIC 0xC0DEFACEu
#define KW_STACK_FILL  0xA5A5A5A5u

#define KW_CONTAINER(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

struct kw_cpu {
    kw_thread_t *current;
    kw_thread_t idle;
    /* This core's run queue: ready threads waiting for THIS core. */
    kw_list_t ready_q[KW_CFG_PRIO_LEVELS];
    uint32_t ready_map;         /* bit p set: ready_q[p] is not empty */
    uint32_t nr_ready;
    uint32_t switches;
    uint32_t busy_ticks;        /* ticks seen running a thread (not idle) */
    uint32_t stamp;             /* port cycle counter at the last accounting */
    uint8_t online;
    uint8_t resched;
};

extern struct kw_cpu kw_cpus[KW_CFG_NUM_CORES];

/* One bit per core. Written as a right shift because 1u << 32 is undefined with 32 cores. */
#define KW_CORE_MASK_ALL (0xFFFFFFFFu >> (32 - KW_CFG_NUM_CORES))

/* Use this instead of &kw_cpus[core]. With one core the result is a constant: smaller code, and
 * the compiler knows that no other element exists (-Warray-bounds at -O2). */
static inline struct kw_cpu *kw_cpu_ptr(uint32_t core)
{
#if KW_CFG_NUM_CORES == 1
    (void)core;
    return &kw_cpus[0];
#else
    return &kw_cpus[core];
#endif
}

extern uint32_t kw_klock;
extern uint32_t kw_lock_stat;   /* kernel lock acquisitions (KW_CFG_LOCK_STATS) */

/* ---- kernel lock: interrupts masked + global spinlock ------------------ */
static inline kw_key_t kw_lock(void)
{
    kw_key_t key = kw_arch_irq_save();
    while (__atomic_exchange_n(&kw_klock, 1u, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&kw_klock, __ATOMIC_RELAXED))
            kw_arch_cpu_relax();
    }
#if KW_CFG_LOCK_STATS
    kw_lock_stat++;
#endif
    return key;
}

static inline void kw_unlock(kw_key_t key)
{
    __atomic_store_n(&kw_klock, 0u, __ATOMIC_RELEASE);
    kw_arch_irq_restore(key);
}

/* ---- object locks ------------------------------------------------------ */
/* Every kernel object has its own spinlock for its own state (count,
 * owner, buffer...). The kernel lock is needed only to make a thread wait
 * or to wake one.
 *
 *   fast path  object lock only. Allowed when nobody waits on the object
 *              (nwait == 0) and the operation completes immediately.
 *   slow path  kernel lock, then nwait++, then object lock. Wait queues
 *              are touched only here, under the kernel lock.
 *
 * Lock order is kernel -> object; a fast path never takes the kernel lock
 * while it holds an object lock. A fast path reads nwait under the object
 * lock, and a slow path raises nwait before taking that lock and looking at
 * the state, so the two cannot both miss each other. */
static inline void kw_raw_lock(kw_spinlock_t *l)    /* interrupts already masked */
{
    while (__atomic_exchange_n(&l->locked, 1u, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&l->locked, __ATOMIC_RELAXED))
            kw_arch_cpu_relax();
    }
}

static inline void kw_raw_unlock(kw_spinlock_t *l)
{
    __atomic_store_n(&l->locked, 0u, __ATOMIC_RELEASE);
}

static inline uint32_t kw_nwait(const uint32_t *nwait)
{
    return __atomic_load_n(nwait, __ATOMIC_SEQ_CST);
}

/* Slow path entry / exit; the kernel lock is held around both. */
static inline void kw_slow_enter(kw_spinlock_t *l, uint32_t *nwait)
{
    (void)__atomic_add_fetch(nwait, 1u, __ATOMIC_SEQ_CST);
    kw_raw_lock(l);
}

static inline void kw_slow_leave(kw_spinlock_t *l, uint32_t *nwait)
{
    kw_raw_unlock(l);
    (void)__atomic_sub_fetch(nwait, 1u, __ATOMIC_SEQ_CST);
}

/* Slow path exit by blocking, after kw_wait_prepare(). Releases the object
 * lock (l may be NULL) and the kernel lock, waits, and takes the thread out
 * of nwait again. Returns the wake-up result with no lock held. */
int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait);

/* ---- lists ------------------------------------------------------------- */
static inline void kw_list_init(kw_list_t *l) { l->next = l->prev = l; }
static inline int kw_list_empty(const kw_list_t *l) { return l->next == l; }
static inline void kw_list_insert_before(kw_node_t *pos, kw_node_t *n)
{
    n->prev = pos->prev;
    n->next = pos;
    pos->prev->next = n;
    pos->prev = n;
}
static inline void kw_list_remove(kw_node_t *n)
{
    n->prev->next = n->next;
    n->next->prev = n->prev;
    n->next = n->prev = n;
}

/* ---- scheduler services (kernel lock must be held) --------------------- */
static inline kw_thread_t *kw_current(void)
{
    return kw_cpus[kw_arch_core_id()].current;
}
/* First (highest priority, longest waiting) thread of a wait queue or NULL. */
static inline kw_thread_t *kw_waitq_first(kw_list_t *q)
{
    return kw_list_empty(q) ? NULL : KW_CONTAINER(q->next, kw_thread_t, node);
}
/* Mark the calling thread blocked on q (may be NULL) with a timeout. */
void kw_wait_prepare(kw_list_t *q, uint32_t timeout);
/* Release the kernel lock, switch away, return the wake-up result. */
int kw_wait_commit(kw_key_t key);
/* Same, with an absolute deadline (timed == 0: wait forever). */
void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t deadline);
kw_tick_t kw_now_locked(void);
/* Wake pollers of an object whose pollq this is. */
void kw_poll_notify(kw_list_t *pollq);
/* Unlink the poll events of a thread that is being aborted. */
void kw_poll_cancel(kw_thread_t *t);
/* Fully release a mutex owned by `cur`. Kernel lock and m->lock held. */
void kw_mutex_release_locked(kw_mutex_t *m, kw_thread_t *cur);
/* Wake a blocked thread with the given result. */
void kw_unblock(kw_thread_t *t, int result);
/* Recompute a thread's effective priority from its base priority and the
 * waiters of the mutexes it owns, then propagate along the blocking chain. */
void kw_prio_update(kw_thread_t *t);

/* Post `reason` to a core and interrupt it. */
void kw_ipi_raise(uint32_t core, uint32_t reason);
void kw_smp_init(void);

void *kw_sched_swap(void *sp);
void kw_thread_trampoline(kw_thread_t *t);
void kw_idle_loop(void);

#endif /* KW_INTERNAL_H */
