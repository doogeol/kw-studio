/* kw-rtos kernel internals shared by kernel sources and ports. */
#ifndef KW_INTERNAL_H
#define KW_INTERNAL_H

#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_atomic.h>

#define KW_ST_READY     KW_THREAD_READY
#define KW_ST_RUNNING   KW_THREAD_RUNNING
#define KW_ST_BLOCKED   KW_THREAD_BLOCKED
#define KW_ST_SUSPENDED KW_THREAD_SUSPENDED
#define KW_ST_DEAD      KW_THREAD_DEAD

/* KW_TO_TIMER_LOCKED: a timer of the kernel whose callback runs with the kernel lock held, so whoever stops it under that
 * lock knows that no callback comes any more. */
enum { KW_TO_THREAD = 0, KW_TO_TIMER, KW_TO_TIMER_LOCKED };

#define KW_CPU_NONE    0xFFu
#define KW_TICK_NEVER  (~(kw_tick_t)0)
#define KW_PRIO_IDLE   KW_CFG_PRIO_LEVELS
#define KW_STACK_MAGIC 0xC0DEFACEu
#define KW_STACK_FILL  0xA5A5A5A5u

/* A function for what seldom happens: the code around the call needs no registers for it. */
#define KW_SLOW static __attribute__((noinline))

#define KW_CONTAINER(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

struct kw_cpu {
#if KW_CFG_NUM_CORES > 1
    kw_thread_t *current;
#endif
    kw_thread_t idle;
    /* This core's run queue: ready threads waiting for THIS core. */
    kw_list_t ready_q[KW_CFG_PRIO_LEVELS];
    uint32_t ready_map;         /* bit p set: ready_q[p] is not empty */
    uint32_t nr_ready;
    uint32_t switches;
    kw_tick_t busy_ticks;       /* ticks seen running a thread (not idle) */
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

/* The thread that runs on the core of `cpu`, a struct kw_cpu *: a place that can be read and written. One core: a word of
 * its own, which built-in code reads as kw_thread_self() (kw/kw.h). */
#if KW_CFG_NUM_CORES == 1
extern kw_thread_t *kw_cur_up;
#define kw_cpu_current(cpu) (*((void)(cpu), &kw_cur_up))
#else
#define kw_cpu_current(cpu) ((cpu)->current)
#endif

/* True where a call must not wait: in an interrupt handler, or in a thread
 * that had interrupts masked (kw_irq_lock(), kw_spin_lock()) when it took the
 * kernel lock with `key`. */
#define kw_noblock(key) (kw_arch_in_isr() || !KW_ARCH_KEY_UNMASKED(key))

extern uint32_t kw_lock_stat;   /* kernel lock acquisitions (KW_CFG_LOCK_STATS) */

/* KW_THREAD_NAME_LEN characters, cut to fit; NULL gives "". The name of another thread is copied under the
 * kernel lock: the string may go with its thread. */
void kw_copy_name(char *to, const char *name);

/* One word load without any ordering. Kernel only: where another core writes the word, the code around the
 * load says why it needs no barrier or has one. */
static inline uint32_t kw_atomic_get_relaxed(const uint32_t *p) { return kw_arch_load(p); }

/* ---- kernel lock: interrupts masked + global spinlock ------------------ */
kw_key_t kw_lock(void);
void kw_unlock(kw_key_t key);
#if KW_CFG_LOCK_DEBUG
extern uint32_t kw_klock_owner;         /* core + 1 of the holder, 0: free. Also in one-core builds */
#define KW_ASSERT_KLOCK() \
    do { if (kw_atomic_get_relaxed(&kw_klock_owner) != kw_arch_core_id() + 1u) kw_fatal_hook(2, NULL); } while (0)
#else
#define KW_ASSERT_KLOCK() ((void)0)
#endif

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
#define kw_raw_lock(l)   kw_spin_acquire(&(l)->locked)  /* interrupts already masked */
#define kw_raw_unlock(l) kw_spin_release(&(l)->locked)
#define kw_nwait(nwait)  kw_atomic_get_relaxed(nwait)

/* Waiter counts are written under the kernel lock only, so plain stores do.
 * No barrier behind the increment: the object lock follows, and taking it is
 * a full barrier. */
static inline void kw_nwait_inc(uint32_t *nwait) { KW_ASSERT_KLOCK(); kw_arch_store(nwait, *nwait + 1u); }
static inline void kw_nwait_dec(uint32_t *nwait) { KW_ASSERT_KLOCK(); kw_arch_store(nwait, *nwait - 1u); }

/* Slow path entry / exit; the kernel lock is held around both. The release of
 * the object lock is the last access of a slow path to the object: whoever
 * waited for it may destroy it from then on. */
void kw_slow_enter(kw_spinlock_t *l, uint32_t *nwait);
void kw_slow_leave(kw_spinlock_t *l, uint32_t *nwait);

/* kw_queue_remove() for a caller that holds the lock of the queue. */
int kw_queue_remove_locked(kw_queue_t *q, void *item);
/* kw_queue_append() that hands nothing over: the item stays in the queue, where kw_queue_remove() finds it, until a getter
 * that runs takes it. A getter that waited comes back with NULL and has to ask again. The second one: kernel lock held. */
void kw_queue_append_keep(kw_queue_t *q, void *item);
void kw_queue_append_keep_locked(kw_queue_t *q, void *item);

/* Slow path exit by blocking, after kw_wait_prepare(). Both release the object
 * lock (l may be NULL) and the kernel lock, wait, and return the wake-up result.
 * kw_wait_block() comes back with the kernel lock held again (*key) and the
 * caller still counted in *nwait. The caller finishes its work on the object in
 * this hold and lowers the count in it (kw_nwait_dec(), kw_slow_leave()), or
 * blocks again.
 * kw_wait_finish() lowers the count at once and returns with no lock held: its
 * caller does not touch the object afterwards.
 * Rule that kw_thread_scan_range() relies on: from the start of a wait to the
 * last access of the call, the waiting thread is on the object's wait queue or
 * has wait_counter set, or it holds the kernel lock. */
int kw_wait_block(kw_key_t *key, kw_spinlock_t *l, uint32_t *nwait);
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
extern kw_list_t kw_all_threads;        /* every thread but the idle ones, until it is dead and off its core */

#if KW_CFG_MODULES
/* Memory of a module, [lo, hi): true for the objects and functions in it. */
#define KW_IN_RANGE(p) ((uintptr_t)(p) - lo < hi - lo)
#endif

static inline kw_thread_t *kw_current(void)
{
    return kw_cpu_current(kw_cpu_ptr(kw_arch_core_id()));
}
/* First (highest priority, longest waiting) thread of a wait queue or NULL. */
static inline kw_thread_t *kw_waitq_first(kw_list_t *q)
{
    return kw_list_empty(q) ? NULL : KW_CONTAINER(q->next, kw_thread_t, node);
}
/* Mark the calling thread blocked on q (may be NULL) with a timeout. A thread
 * that kw_thread_abort() has ended meanwhile stays dead: it waits for nothing
 * and leaves its core in kw_wait_commit(). */
void kw_wait_prepare(kw_list_t *q, uint32_t timeout);
/* Release the kernel lock, switch away, return the wake-up result. KW_EISR: the
 * caller had interrupts masked, no switch was possible and the wait is undone.
 * A call that changes something before it waits, or that would try again, has
 * to test kw_noblock() before kw_wait_prepare(). */
int kw_wait_commit(kw_key_t key);
/* Same, with an absolute deadline (timed == 0: wait forever). */
void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t deadline);
kw_tick_t kw_now_locked(void);
/* kw_timer_stop(). Returns non-zero if the timer was running. */
int kw_timer_stop_locked(kw_timer_t *t);
/* Wake pollers of an object whose pollq this is. */
void kw_poll_notify(kw_list_t *pollq);
/* n items of `size` bytes at mem: 0 if mem is NULL or if they leave 32 bits or the address space. */
int kw_area_ok(const void *mem, uint32_t size, uint32_t n);
/* Unlink the poll events of a thread that is being aborted. */
void kw_poll_cancel(kw_thread_t *t);
/* Fully release a mutex owned by `cur`. Kernel lock and m->lock held. */
void kw_mutex_release_locked(kw_mutex_t *m, kw_thread_t *cur);
/* Wake a blocked thread with the given result. With any but KW_OK the caller holds no object lock. */
void kw_unblock(kw_thread_t *t, int result);
/* A thread has left the wait queue of m, or the writer queue of l, without the lock: time limit, abort or KW_EISR. It
 * still counts in nwait, so the object is there. Kernel lock held, no object lock. */
void kw_mutex_waiter_left(kw_mutex_t *m);
void kw_rwlock_writer_left(kw_rwlock_t *l);
#define KW_WAIT_WRITER 0x80u    /* kw_thread_t.wait_opt while a thread is on kw_rwlock_t.wq; no KW_EVT_* option */
/* Recompute a thread's effective priority from its base priority and the
 * waiters of the mutexes it owns, then propagate along the blocking chain. */
void kw_prio_update(kw_thread_t *t);

void kw_smp_init(void);
/* True while t is inside kw_smp_call() and other cores may use what it gave them. It must not end then: its stack may
 * hold the argument, and nobody else could begin a call. Kernel lock held, or t is the thread that runs here. */
#if KW_CFG_NUM_CORES > 1
int kw_smp_calling(const kw_thread_t *t);
#else
#define kw_smp_calling(t) ((void)(t), 0)
#endif
/* kw_thread_t.abort_req: a thread that is to end, but not yet. Its own core looks in kw_sched_swap(). */
#define KW_ABORT_NO_MUTEX 1u    /* as soon as it owns no mutex: kw_thread_scan_range() */
#define KW_ABORT_NO_CALL  2u    /* as soon as it has left kw_smp_call(): kw_thread_abort() */
#if KW_CFG_SYS_HEAP
void kw_sys_heap_init(void);     /* kw_sys_heap.c */
#endif

#endif /* KW_INTERNAL_H */
