/* kw-rtos kernel internals shared by kernel sources and ports.
 * 커널 소스와 포트가 공유하는 kw-rtos 커널 내부 정의다. */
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
 * lock knows that no callback comes any more.
 * KW_TO_TIMER_LOCKED는 커널 잠금을 잡고 콜백을 실행하는 커널 타이머다. 따라서 같은 잠금을 잡고 타이머를 멈추면 더 이상 콜백이
 * 오지 않음을 보장한다. */
enum { KW_TO_THREAD = 0, KW_TO_TIMER, KW_TO_TIMER_LOCKED };

#define KW_CPU_NONE    0xFFu
#define KW_LOCAL_RR (KW_CFG_NUM_CORES > 1 && !KW_CFG_SMP_AUTO_MIGRATE && KW_CFG_TIME_SLICE_TICKS > 0)
#define KW_TICK_NEVER  (~(kw_tick_t)0)
#define KW_PRIO_IDLE   KW_CFG_PRIO_LEVELS
#define KW_STACK_MAGIC 0xC0DEFACEu
#define KW_STACK_FILL  0xA5A5A5A5u

/* A function for what seldom happens: the code around the call needs no registers for it.
 * 드물게 일어나는 일을 함수로 분리해 호출 주변 코드가 그 일을 위해 레지스터를 확보할 필요가 없게 한다. */
#define KW_SLOW static __attribute__((noinline))

#define KW_CONTAINER(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))

struct kw_cpu {
#if KW_CFG_NUM_CORES > 1
    kw_thread_t *current;
#endif
    kw_thread_t idle;
    /* This core's run queue: ready threads waiting for THIS core.
     * 이 코어의 실행 큐다. 이 코어를 기다리는 준비 상태의 스레드가 들어 있다. */
    kw_list_t ready_q[KW_CFG_PRIO_LEVELS];
    uint32_t ready_map;         /* bit p set: ready_q[p] is not empty / 비트 p가 설정되면 ready_q[p]가 비어 있지 않다 */
    uint32_t nr_ready;
    uint32_t switches;
    kw_tick_t busy_ticks;       /* ticks seen running a thread (not idle)
                                 * 유휴 스레드 이외의 스레드가 실행 중일 때 관측한 tick 수 */
    uint32_t stamp;             /* port cycle counter at the last accounting / 마지막 집계 시점의 포트 사이클 카운터 */
#if KW_LOCAL_RR
    /* The owner accumulates ticks without the scheduler lock until a switch or carry.
     * 실행할 다른 스레드가 없으면 전환하거나 넘칠 때까지 해당 코어에 실행 시간을 모은다. */
    uint32_t local_cycles;
#endif
    /* One reservation, consumed on dispatch. Only this CPU writes the active budget.
     * 실행 시 예약을 소비한다. 실행 중 남은 시간은 해당 코어만 바꾼다. */
    kw_thread_t *urgent;
#ifdef kw_board_time_us32
    uint32_t urgent_start;
#endif
    uint8_t urgent_left;
#ifdef KW_ARCH_TICK_PENDING
    uint8_t tick_before_dispatch;
#endif
    uint8_t online;
    uint8_t resched;
#if KW_IPI_PACKETS
    uint8_t ipi_deferred, ipi_batches, ipi_throttled;
#endif
};

extern struct kw_cpu kw_cpus[KW_CFG_NUM_CORES];

#ifdef KW_ARCH_TICK_STAMP
void kw_tick_catch_up(uint32_t elapsed);
#endif

/* One bit per core. Written as a right shift because 1u << 32 is undefined with 32 cores.
 * 코어마다 한 비트씩 쓴다. 코어 32개일 때 1u << 32의 동작이 정의되지 않으므로 오른쪽 시프트로 표현한다. */
#define KW_CORE_MASK_ALL (0xFFFFFFFFu >> (32 - KW_CFG_NUM_CORES))

/* Use this instead of &kw_cpus[core]. With one core the result is a constant: smaller code, and
 * the compiler knows that no other element exists (-Warray-bounds at -O2).
 * &kw_cpus[core] 대신 쓴다. 코어가 하나면 결과가 상수라 코드가 작아지고 컴파일러도 다른 원소가 없음을 안다(-O2에서
 * -Warray-bounds). */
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
 * its own, which built-in code reads as kw_thread_self() (kw/kw.h).
 * struct kw_cpu *인 `cpu`의 코어에서 실행 중인 스레드다. 읽고 쓸 수 있다. 단일 코어에서는 독립된 한 워드로 내장 코드는
 * kw_thread_self()로 읽는다(kw/kw.h). */
#if KW_CFG_NUM_CORES == 1
extern kw_thread_t *kw_cur_up;
#define kw_cpu_current(cpu) (*((void)(cpu), &kw_cur_up))
#else
#define kw_cpu_current(cpu) ((cpu)->current)
#endif

/* True where a call must not wait: in an interrupt handler, or in a thread
 * that had interrupts masked (kw_irq_lock(), kw_spin_lock()) when it took the
 * kernel lock with `key`.
 * 대기하면 안 될 때 참이다. 인터럽트 핸들러이거나 스레드가 `key`로 커널 잠금을 잡을 당시 인터럽트가 막혀 있던
 * 경우다(kw_irq_lock(), kw_spin_lock()). */
#define kw_noblock(key) (kw_arch_in_isr() || !KW_ARCH_KEY_UNMASKED(key))

extern uint32_t kw_lock_stat;   /* kernel lock acquisitions (KW_CFG_LOCK_STATS) / 커널 잠금 획득 횟수(KW_CFG_LOCK_STATS) */

/* KW_THREAD_NAME_LEN characters, cut to fit; NULL gives "". The name of another thread is copied under the
 * kernel lock: the string may go with its thread.
 * 커널 잠금 아래에서 다른 스레드의 이름을 KW_THREAD_NAME_LEN자에 맞춰 잘라 복사한다. NULL이면 ""다. 스레드가 사라질 때
 * 문자열도 사라질 수 있기 때문이다. */
void kw_copy_name(char *to, const char *name);

/* One word load without any ordering. Kernel only: where another core writes the word, the code around the
 * load says why it needs no barrier or has one.
 * 순서를 보장하지 않고 한 워드만 읽는다. 커널 전용이다. 다른 코어가 이 워드에 쓰는 경우 읽기 주변 코드에서 장벽이 필요 없는
 * 이유를 설명하거나 장벽을 둔다. */
static inline uint32_t kw_atomic_get_relaxed(const uint32_t *p) { return kw_arch_load(p); }

/* ---- kernel lock: interrupts masked + global spinlock ------------------
 * 커널 잠금은 인터럽트 마스크와 전역 spinlock을 함께 쓴다. */
kw_key_t kw_lock(void);
void kw_unlock(kw_key_t key);
#if KW_CFG_LOCK_DEBUG
extern uint32_t kw_klock_owner;         /* core + 1 of the holder, 0: free. Also in one-core builds
                                         * 소유 코어 번호 + 1이다. 0이면 비어 있다. 단일 코어 빌드도 같다. */
#define KW_ASSERT_KLOCK() \
    do { if (kw_atomic_get_relaxed(&kw_klock_owner) != kw_arch_core_id() + 1u) kw_fatal_hook(2, NULL); } while (0)
#else
#define KW_ASSERT_KLOCK() ((void)0)
#endif

/* ---- object locks ------------------------------------------------------
 * 객체 잠금 */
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
 * the state, so the two cannot both miss each other.
 * 커널 객체마다 자체 상태(개수, 소유자, 버퍼 등)를 보호하는 spinlock이 있다. 커널 잠금은 스레드를 기다리게 하거나 깨울 때만
 * 필요하다. 빠른 경로에서는 객체 잠금만 잡으며 대기자가 없고(nwait == 0) 연산이 즉시 끝날 때만 허용된다. 느린 경로에서는 커널
 * 잠금을 잡고 nwait++ 후 객체 잠금을 잡는다. 대기 큐에는 이 경로에서 커널 잠금을 잡은 상태로만 접근한다. 잠금 순서는 커널에서
 * 객체 순이다. 빠른 경로에서는 객체 잠금을 잡은 채 커널 잠금을 잡지 않는다. 빠른 경로는 객체 잠금 아래에서 nwait를 읽고 느린
 * 경로는 그 잠금을 잡아 상태를 보기 전에 nwait를 올리므로 두 경로가 서로를 동시에 놓칠 수 없다. */
#define kw_raw_lock(l)   kw_spin_acquire(&(l)->locked)  /* interrupts already masked / 인터럽트는 이미 막혀 있다 */
#define kw_raw_unlock(l) kw_spin_release(&(l)->locked)
#define kw_nwait(nwait)  kw_atomic_get_relaxed(nwait)

/* Waiter counts are written under the kernel lock only, so plain stores do.
 * No barrier behind the increment: the object lock follows, and taking it is
 * a full barrier.
 * 대기자 수는 커널 잠금을 잡은 상태에서만 바꾸므로 일반 쓰기면 된다. 증가 뒤에는 장벽을 두지 않는다. 바로 이어지는 객체 잠금
 * 획득이 전체 장벽이기 때문이다. */
static inline void kw_nwait_inc(uint32_t *nwait) { KW_ASSERT_KLOCK(); kw_arch_store(nwait, *nwait + 1u); }
static inline void kw_nwait_dec(uint32_t *nwait) { KW_ASSERT_KLOCK(); kw_arch_store(nwait, *nwait - 1u); }

/* Slow path entry / exit; the kernel lock is held around both. The release of
 * the object lock is the last access of a slow path to the object: whoever
 * waited for it may destroy it from then on.
 * 느린 경로에 들어가거나 나올 때 쓴다. 양쪽 모두 커널 잠금을 잡고 호출한다. 객체 잠금을 푸는 것이 느린 경로의 마지막 객체
 * 접근이다. 그때부터 대기했던 쪽에서 객체를 없애도 된다. */
void kw_slow_enter(kw_spinlock_t *l, uint32_t *nwait);
void kw_slow_leave(kw_spinlock_t *l, uint32_t *nwait);

/* kw_queue_remove() for a caller that holds the lock of the queue.
 * 큐 잠금을 이미 잡은 호출자용 kw_queue_remove()다. */
int kw_queue_remove_locked(kw_queue_t *q, void *item);
/* kw_queue_append() that hands nothing over: the item stays in the queue, where kw_queue_remove() finds it, until a getter
 * that runs takes it. A getter that waited comes back with NULL and has to ask again. The second one: kernel lock held.
 * 항목을 직접 넘기지 않는 kw_queue_append()다. 실행 중인 수신자가 가져갈 때까지 항목은 큐에 남아 kw_queue_remove()로 찾을 수
 * 있다. 기다리던 수신자는 NULL을 받고 다시 요청해야 한다. 두 번째 함수는 커널 잠금을 잡고 호출한다. */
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
 * has wait_counter set, or it holds the kernel lock.
 * kw_wait_prepare() 뒤 대기에 들어가며 느린 경로를 빠져나간다. 두 함수 모두 객체 잠금(l은 NULL이어도 됨)과 커널 잠금을 풀고
 * 기다린 뒤 깨어난 결과를 반환한다. kw_wait_block()은 커널 잠금을 다시 잡은 채(*key) 반환하며 호출자는 여전히 *nwait에
 * 포함된다. 호출자는 잠금을 잡은 동안 객체 작업을 마치고 대기자 수를 줄이거나(kw_nwait_dec(), kw_slow_leave()) 다시 대기한다.
 * kw_wait_finish()는 즉시 수를 줄이고 잠금 없이 반환하므로 호출자가 이후 객체에 접근하지 않는다. kw_thread_scan_range()는 다음
 * 규칙에 의존한다. 대기 시작부터 호출의 마지막 접근까지 대기 스레드는 객체 대기 큐에 있거나 wait_counter가 설정돼 있거나 커널
 * 잠금을 잡고 있다. */
int kw_wait_block(kw_key_t *key, kw_spinlock_t *l, uint32_t *nwait);
int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait);

/* ---- lists -------------------------------------------------------------
 * 리스트 */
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

/* ---- scheduler services (kernel lock must be held) ---------------------
 * 스케줄러 기능(커널 잠금을 잡고 호출) */
extern kw_list_t kw_all_threads;        /* every thread but the idle ones, until it is dead and off its core
                                         * 유휴 스레드 이외의 모든 스레드를 종료되고 코어에서 내려올 때까지 관리한다 */

#if KW_CFG_MODULES
/* Memory of a module, [lo, hi): true for the objects and functions in it.
 * 모듈의 메모리 범위 [lo, hi)에 속한 객체와 함수이면 참이다. */
#define KW_IN_RANGE(p) ((uintptr_t)(p) - lo < hi - lo)
#endif

static inline kw_thread_t *kw_current(void)
{
    return kw_cpu_current(kw_cpu_ptr(kw_arch_core_id()));
}
/* First (highest priority, longest waiting) thread of a wait queue or NULL.
 * 대기 큐의 첫 스레드(우선순위가 가장 높고 가장 오래 기다린 스레드) 또는 NULL이다. */
static inline kw_thread_t *kw_waitq_first(kw_list_t *q)
{
    return kw_list_empty(q) ? NULL : KW_CONTAINER(q->next, kw_thread_t, node);
}
/* Mark the calling thread blocked on q (may be NULL) with a timeout. A thread
 * that kw_thread_abort() has ended meanwhile stays dead: it waits for nothing
 * and leaves its core in kw_wait_commit().
 * 호출 스레드를 q에서 타임아웃과 함께 대기하는 상태로 표시한다. q는 NULL이어도 된다. 그사이에 kw_thread_abort()로 종료된
 * 스레드는 종료 상태를 유지한다. 기다리지 않고 kw_wait_commit()에서 코어를 떠난다. */
void kw_wait_prepare(kw_list_t *q, uint32_t timeout);
/* Release the kernel lock, switch away, return the wake-up result. KW_EISR: the
 * caller had interrupts masked, no switch was possible and the wait is undone.
 * A call that changes something before it waits, or that would try again, has
 * to test kw_noblock() before kw_wait_prepare().
 * 커널 잠금을 풀고 다른 스레드로 전환한 뒤 깨어난 결과를 반환한다. KW_EISR은 호출자가 인터럽트를 막아 전환할 수 없어 대기를
 * 취소했다는 뜻이다. 대기 전에 무언가를 바꾸거나 재시도할 호출은 kw_wait_prepare() 전에 kw_noblock()을 검사해야 한다. */
int kw_wait_commit(kw_key_t key);
/* Same, with an absolute deadline (timed == 0: wait forever).
 * 위와 같지만 절대 기한을 사용한다. timed == 0이면 무한정 기다린다. */
void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t deadline);
kw_tick_t kw_now_locked(void);
/* kw_timer_stop(). Returns non-zero if the timer was running.
 * kw_timer_stop()과 같다. 타이머가 실행 중이었다면 0이 아닌 값을 반환한다. */
int kw_timer_stop_locked(kw_timer_t *t);
/* Wake pollers of an object whose pollq this is.
 * 이 pollq가 속한 객체를 폴링하는 스레드를 깨운다. */
void kw_poll_notify(kw_list_t *pollq);
/* n items of `size` bytes at mem: 0 if mem is NULL or if they leave 32 bits or the address space.
 * mem에 있는 `size` 바이트짜리 항목 n개를 검사한다. mem이 NULL이거나 32비트 또는 주소 공간을 넘으면 0이다. */
int kw_area_ok(const void *mem, uint32_t size, uint32_t n);
/* Unlink the poll events of a thread that is being aborted.
 * 강제 종료 중인 스레드의 폴링 이벤트 연결을 끊는다. */
void kw_poll_cancel(kw_thread_t *t);
/* Fully release a mutex owned by `cur`. Kernel lock and m->lock held.
 * `cur`가 소유한 mutex를 완전히 해제한다. 커널 잠금과 m->lock을 잡은 상태다. */
void kw_mutex_release_locked(kw_mutex_t *m, kw_thread_t *cur);
/* Wake a blocked thread with the given result. With any but KW_OK the caller holds no object lock.
 * 지정한 결과로 대기 중인 스레드를 깨운다. KW_OK 이외의 결과일 때 호출자는 객체 잠금을 잡고 있지 않다. */
void kw_unblock(kw_thread_t *t, int result);
/* A thread has left the wait queue of m, or the writer queue of l, without the lock: time limit, abort or KW_EISR. It
 * still counts in nwait, so the object is there. Kernel lock held, no object lock.
 * 시간 제한, 강제 종료 또는 KW_EISR 때문에 잠금을 얻지 못하고 m의 대기 큐나 l의 쓰기 큐를 떠난 스레드가 있다. 아직 nwait에
 * 포함돼 있으므로 객체가 살아 있다. 커널 잠금은 잡았고 객체 잠금은 잡지 않았다. */
void kw_mutex_waiter_left(kw_mutex_t *m);
void kw_rwlock_writer_left(kw_rwlock_t *l);
#define KW_WAIT_WRITER 0x80u    /* kw_thread_t.wait_opt while a thread is on kw_rwlock_t.wq; no KW_EVT_* option
                                 * 스레드가 kw_rwlock_t.wq에 있는 동안의 kw_thread_t.wait_opt 값이다. KW_EVT_* 옵션이 아니다. */
/* Recompute a thread's effective priority from its base priority and the
 * waiters of the mutexes it owns, then propagate along the blocking chain.
 * 스레드의 기본 우선순위와 소유한 mutex의 대기자를 기준으로 실제 우선순위를 다시 계산한 뒤 대기 관계를 따라 전파한다. */
void kw_prio_update(kw_thread_t *t);

void kw_smp_init(void);
#if KW_IPI_PACKETS
void kw_ipi_irq_work(uint32_t core, uint32_t reasons);
int kw_ipi_sleeping(const kw_thread_t *t);
void kw_ipi_drain(uint32_t core);
#endif
/* True while t is inside kw_smp_call() and other cores may use what it gave them. It must not end then: its stack may
 * hold the argument, and nobody else could begin a call. Kernel lock held, or t is the thread that runs here.
 * t가 kw_smp_call() 안에 있고 다른 코어가 넘겨받은 값을 사용할 수 있는 동안 참이다. 인자가 t의 스택에 있을 수 있고 다른
 * 호출자도 새 호출을 시작하지 못하므로 이때 t가 종료되면 안 된다. 커널 잠금을 잡았거나 t가 여기서 실행 중인 스레드여야 한다. */
#if KW_CFG_NUM_CORES > 1
int kw_smp_calling(const kw_thread_t *t);
#else
#define kw_smp_calling(t) ((void)(t), 0)
#endif
/* kw_thread_t.abort_req: a thread that is to end, but not yet. Its own core looks in kw_sched_swap().
 * kw_thread_t.abort_req는 종료해야 하지만 아직 종료할 수 없는 스레드를 표시한다. 해당 코어가 kw_sched_swap()에서 확인한다. */
#define KW_ABORT_NO_MUTEX 1u    /* as soon as it owns no mutex: kw_thread_scan_range()
                                 * 소유한 mutex가 없어지는 즉시 종료한다(kw_thread_scan_range()) */
#define KW_ABORT_NO_CALL  2u    /* as soon as it has left kw_smp_call(): kw_thread_abort()
                                 * kw_smp_call()에서 나오는 즉시 종료한다(kw_thread_abort()) */
#if KW_CFG_SYS_HEAP
void kw_sys_heap_init(void);     /* kw_sys_heap.c / kw_sys_heap.c에서 제공 */
#endif

#endif /* KW_INTERNAL_H / KW_INTERNAL_H 끝 */
