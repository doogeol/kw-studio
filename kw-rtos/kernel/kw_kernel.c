/* kw-rtos kernel: SMP scheduler, threads, time, software timers.
 *
 * Locking model: one global kernel lock (interrupts masked + spinlock)
 * protects all kernel state. Critical sections are short and bounded.
 *
 * Scheduling invariants (all under the kernel lock):
 *  - A thread is linked in a ready queue iff state == READY, and then it is
 *    on no CPU (cpu == KW_CPU_NONE).
 *  - A thread that is current on a CPU keeps cpu != KW_CPU_NONE until that
 *    CPU has saved its context in kw_sched_swap(). If it is woken before
 *    that, it simply becomes RUNNING again and is never queued, so no other
 *    core can resume a context that is still live.
 * kw-rtos 커널의 SMP 스케줄러, 스레드, 시간, 소프트웨어 타이머다. 전역 커널 잠금 하나(인터럽트 마스크와 spinlock)로 커널 상태
 * 전체를 보호한다. 임계 구역은 짧으며 실행 시간에 상한이 있다. 커널 잠금 아래에서 다음 스케줄링 규칙을 항상 지킨다. 스레드는
 * state == READY일 때만, 그리고 그때는 반드시 준비 큐에 연결되며 어느 CPU에도 배정되지 않는다(cpu == KW_CPU_NONE). CPU에서
 * 실행 중인 스레드는 해당 CPU가 kw_sched_swap()에서 문맥을 저장할 때까지 cpu != KW_CPU_NONE을 유지한다. 그전에 깨어나면 큐에
 * 넣지 않고 바로 RUNNING으로 되돌린다. 그래야 다른 코어가 아직 사용 중인 문맥을 재개하지 못한다. */
#include "kw_internal.h"
#include <kw/linker.h>
#if KW_CFG_CRASH_RECORD
#include <kw/crash.h>
#endif
#if KW_CFG_LOG_LEVEL > 0
#include <kw/log.h>                 /* kw_log_kick(), kw_log_thread_gone(); this file writes no messages
                                     * kw_log_kick(), kw_log_thread_gone()용이다. 이 파일은 메시지를 쓰지 않는다. */
#endif

/* An image without a source of the tick would build and start, and every sleep and time-out would wait for ever.
 * tick 소스가 없는 이미지도 빌드되고 시작되지만 모든 수면과 타임아웃이 영원히 끝나지 않는다. */
#if KW_CFG_TICK_FROM_SYSTIMER
#include "devicetree_generated.h"
#ifndef kw_soc_clock_start
#error "KW_CFG_TICK_FROM_SYSTIMER=1: nothing starts the tick: the kw_soc.h of the chip must define kw_soc_clock_start() (kw/systimer.h)"
#endif
#ifndef KW_DT_SYSTEM_TIMER
#error "KW_CFG_TICK_FROM_SYSTIMER=1: the devicetree must name the device of the tick, /chosen/kw,system-timer (kw/systimer.h)"
#endif
#endif

struct kw_cpu kw_cpus[KW_CFG_NUM_CORES];
#if KW_CFG_NUM_CORES == 1
kw_thread_t *kw_cur_up;
#endif

static kw_list_t timeouts;
kw_list_t kw_all_threads;
uint32_t kw_lock_stat;

/* Time. kw_now is the tick up to which timeouts have been processed. It is
 * written only under the kernel lock, through set_now(), and may be read
 * without the lock using the sequence counter.
 * 시간 관리다. kw_now는 타임아웃 처리를 마친 마지막 tick이다. 커널 잠금을 잡고 set_now()로만 쓰며 시퀀스 카운터를 이용하면
 * 잠금 없이 읽을 수 있다. */
static volatile kw_tick_t kw_now;
static uint32_t now_seq;
#if KW_CFG_TICKLESS
static uint32_t expire_hint;    /* low 32 bits of the earliest deadline / 가장 이른 기한의 하위 32비트 */
#endif

static void set_now(kw_tick_t v)
{
    KW_ASSERT_KLOCK();
    kw_arch_store(&now_seq, now_seq + 1u);      /* odd: changing / 홀수면 변경 중 */
    kw_smp_mb();
    kw_now = v;
    kw_smp_mb();
    kw_arch_store(&now_seq, now_seq + 1u);
}

/* Current time, kernel lock held. With a shared clock (tickless) time moves
 * on by itself; kw_now only follows when timeouts are processed.
 * 커널 잠금을 잡고 현재 시각을 구한다. 공유 시계(tickless)가 있으면 시간은 스스로 흐르고 kw_now는 타임아웃을 처리할 때만
 * 따라간다. */
static kw_tick_t cur_time(void)
{
#if KW_CFG_TICKLESS
    kw_tick_t t = kw_arch_clock_ticks();
    return t > kw_now ? t : kw_now;
#else
    return kw_now;
#endif
}

/* Charge the CPU time since the last call on this core to `t`.
 * 이 코어의 직전 호출부터 지금까지 사용한 CPU 시간을 `t`에 더한다. */
static void account(struct kw_cpu *cpu, kw_thread_t *t)
{
    uint32_t now = kw_arch_cycles_local();
    t->run_cycles += (uint32_t)(now - cpu->stamp);
#if KW_LOCAL_RR
    t->run_cycles += cpu->local_cycles;
    cpu->local_cycles = 0;
#endif
    cpu->stamp = now;
}

__attribute__((weak)) void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)code;
    (void)thread;
    (void)kw_arch_irq_save();
#if KW_CFG_CRASH_RECORD
    if (code != 4)                      /* a CPU fault: kw_fault_handle() has recorded it
                                         * CPU 결함은 kw_fault_handle()이 기록했다 */
        kw_crash_capture(KW_CRASH_FATAL, (uint32_t)code, thread, NULL, (uint32_t)(uintptr_t)__builtin_return_address(0), 0u);
#endif
    for (;;)
        kw_arch_cpu_relax();
}

/* ---- kernel lock and object locks --------------------------------------
 * 커널 잠금과 객체 잠금 */
#if KW_CFG_NUM_CORES > 1 && KW_CFG_KLOCK_FAIR
/* First come, first served: a core draws a ticket and waits for its number.
 * 먼저 온 순서로 처리한다. 각 코어는 번호표를 뽑고 자기 차례를 기다린다. */
static KW_ARCH_SHARED_DATA uint32_t klock_next;
static KW_ARCH_SHARED_DATA uint32_t klock_serving;

static void klock_acquire(void)
{
    uint32_t my = kw_atomic_add(&klock_next, 1u);
    while (kw_atomic_get_relaxed(&klock_serving) != my)
        kw_arch_cpu_relax();
    kw_smp_mb();
}

static void klock_release(void)
{
    kw_smp_mb();
    kw_arch_store(&klock_serving, klock_serving + 1u);  /* only the holder writes it / 소유자만 쓴다 */
}
#elif KW_CFG_NUM_CORES > 1
static KW_ARCH_SHARED_DATA uint32_t klock;
#define klock_acquire() kw_spin_acquire(&klock)
#define klock_release() kw_spin_release(&klock)
#else
#define klock_acquire() ((void)0)
#define klock_release() ((void)0)
#endif
#if KW_CFG_LOCK_DEBUG
uint32_t kw_klock_owner;
#endif

kw_key_t kw_lock(void)
{
    kw_key_t key = kw_arch_irq_save();
#if KW_CFG_LOCK_DEBUG
    if (kw_atomic_get_relaxed(&kw_klock_owner) == kw_arch_core_id() + 1u)
        kw_fatal_hook(2, NULL);         /* this core holds it: it would wait for itself
                                         * 이 코어가 잡고 있으므로 자신을 기다리게 된다 */
#endif
    klock_acquire();
#if KW_CFG_LOCK_DEBUG
    kw_arch_store(&kw_klock_owner, kw_arch_core_id() + 1u);
#endif
#if KW_CFG_LOCK_STATS
    kw_lock_stat++;
#endif
    return key;
}

/* The lock, not the interrupt mask.
 * 잠금 자체만 해당한다. 인터럽트 마스크는 제외한다. */
static void klock_drop(void)
{
#if KW_CFG_LOCK_DEBUG
    kw_arch_store(&kw_klock_owner, 0u);
#endif
    klock_release();
}

void kw_unlock(kw_key_t key)
{
    klock_drop();
    kw_arch_irq_restore(key);
}

void kw_slow_enter(kw_spinlock_t *l, uint32_t *nwait)
{
    kw_nwait_inc(nwait);
    kw_raw_lock(l);
}

void kw_slow_leave(kw_spinlock_t *l, uint32_t *nwait)
{
    kw_nwait_dec(nwait);
    kw_raw_unlock(l);           /* last: whoever gets the lock next may destroy the object
                                 * 마지막 접근이다. 다음에 잠금을 얻는 쪽이 객체를 없앨 수 있다. */
}

/* ---- per-core run queues -----------------------------------------------
 * 코어별 실행 큐 */
/* A ready thread belongs to exactly one queue. By default rq also records its
 * home while running or blocked. The optional migrating policy pushes and pulls
 * ready threads between queues within their allowed mask.
 * 준비된 스레드는 한 큐에만 속한다. 기본 정책에서는 실행 중이거나 대기 중일 때도 rq에
 * 배정된 코어를 보관한다. 자동 이동을 켜면 허용한 코어 사이에서 준비 스레드를 옮긴다. */
static void rq_add(uint32_t core, kw_thread_t *t, int at_head)
{
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    kw_list_t *q = &cpu->ready_q[t->prio];

    kw_list_insert_before(at_head ? q->next : q, &t->node);
    kw_arch_store(&cpu->ready_map, cpu->ready_map | (1u << t->prio));
    cpu->nr_ready++;
    t->rq = (uint8_t)core;
}

static void ready_remove(kw_thread_t *t)
{
    struct kw_cpu *cpu = kw_cpu_ptr(t->rq);

    if (cpu->urgent == t)
        cpu->urgent = NULL;
    kw_list_remove(&t->node);
    if (kw_list_empty(&cpu->ready_q[t->prio]))
        kw_arch_store(&cpu->ready_map, cpu->ready_map & ~(1u << t->prio));
    cpu->nr_ready--;
}

/* Most urgent thread in a core's own queue, or NULL.
 * 해당 코어의 큐에서 우선순위가 가장 높은 스레드 또는 NULL이다. */
static kw_thread_t *rq_best(const struct kw_cpu *cpu)
{
    if (!cpu->ready_map)
        return NULL;
    return KW_CONTAINER(cpu->ready_q[__builtin_ctz(cpu->ready_map)].next,
                        kw_thread_t, node);
}

/* Ask a core to run the scheduler. For another core the flag saves a second
 * interrupt. The calling core pends its switch in any case: another core may
 * have raised the flag already, and its interrupt has no bound on its delay,
 * while the caller relies on the switch at its unmask (kw_wait_commit()).
 * 코어에 스케줄러 실행을 요청한다. 다른 코어에는 플래그로 중복 인터럽트를 피한다. 호출한 코어는 항상 자신의 전환 요청을 걸어
 * 둔다. 다른 코어가 이미 플래그를 올렸어도 그 인터럽트의 지연에는 상한이 없고 호출자는 마스크를 풀 때 전환될 것으로 기대하기
 * 때문이다(kw_wait_commit()). */
static __attribute__((noinline)) void resched_core(uint32_t core)      /* many callers: smaller out of line
     * 호출하는 곳이 많아 별도 함수로 두면 코드가 작아진다 */
{
    struct kw_cpu *cpu = kw_cpu_ptr(core);

#if KW_CFG_NUM_CORES > 1
    if (core != kw_arch_core_id()) {
        if (!cpu->resched) {
            cpu->resched = 1;
            kw_arch_ipi(core);
        }
        return;
    }
#endif
    cpu->resched = 1;
    kw_arch_pend_switch();
}

#if KW_CFG_SMP_AUTO_MIGRATE
/* Would this core switch to a thread of priority `prio` right away? Cores
 * with a reschedule already pending are left alone: they are about to pick
 * for themselves.
 * 이 코어가 우선순위 `prio`인 스레드로 즉시 전환할 수 있는지 확인한다. 재스케줄링 요청이 이미 있으면 곧 직접 고를 것이므로
 * 건드리지 않는다. */
static int core_can_take(const struct kw_cpu *cpu, uint32_t prio)
{
    return cpu->online && !cpu->resched && !cpu->urgent_left &&
           !kw_cpu_current(cpu)->sched_lock && kw_cpu_current(cpu)->prio > prio;
}

/* A core that can run `t` now: the one it last ran on if possible, else an
 * idle one, else the one running the least urgent thread. -1 if none.
 * `exclude` is a core not to consider (KW_CPU_NONE for no exclusion).
 * 지금 `t`를 실행할 수 있는 코어를 찾는다. 가능하면 마지막으로 실행했던 코어, 다음은 유휴 코어, 마지막은 가장 우선순위가 낮은
 * 스레드를 실행하는 코어다. 없으면 -1이다. `exclude`는 검색에서 뺄 코어이며 KW_CPU_NONE이면 제외하지 않는다. */
static int find_target(const kw_thread_t *t, uint32_t exclude)
{
#if KW_CFG_NUM_CORES == 1
    return (exclude != 0u && core_can_take(kw_cpu_ptr(0), t->prio)) ? 0 : -1;
#else
    uint32_t self = kw_arch_core_id();
    uint32_t best_prio = t->prio, c;
    int best = -1;

    if (exclude != KW_CPU_NONE && kw_cpus[exclude].urgent == t)
        return -1;
    c = t->last_cpu;
    if (c != KW_CPU_NONE && c != exclude && (t->affinity & (1u << c)) &&
        core_can_take(kw_cpu_ptr(c), t->prio))
        return (int)c;
    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        const struct kw_cpu *cpu = kw_cpu_ptr(c);
        uint32_t p;
        if (c == exclude || !(t->affinity & (1u << c)) ||
            !core_can_take(cpu, t->prio))
            continue;
        p = kw_cpu_current(cpu)->prio;
        if (p > best_prio || (best >= 0 && p == best_prio && c == self)) {
            best = (int)c;
            best_prio = p;
        }
    }
    return best;
#endif
}

/* Add `t` to a core's queue. If that core has a reschedule pending, the
 * thread at the front of its queue was promised that core; when `t` takes
 * the front instead, the displaced thread is offered to another core right
 * away rather than after this core has rescheduled.
 * 코어 큐에 `t`를 추가한다. 재스케줄링 요청이 대기 중이면 큐 맨 앞의 스레드가 이 코어를 쓸 예정이었다. `t`가 맨 앞으로
 * 들어가면 밀려난 스레드를 이 코어의 재스케줄링까지 기다리지 않고 곧바로 다른 코어에 제안한다. */
static void rq_add_fair(uint32_t core, kw_thread_t *t, int at_head)
{
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    kw_thread_t *front = cpu->resched ? rq_best(cpu) : NULL;

    rq_add(core, t, at_head);
    if (front && rq_best(cpu) != front) {
        int target = find_target(front, core);
        if (target >= 0) {
            ready_remove(front);
            rq_add((uint32_t)target, front, 0);
            resched_core((uint32_t)target);
        }
    }
}

/* Put a ready thread on a run queue.
 * 준비된 스레드를 실행 큐에 넣는다. */
static void enqueue_ready(kw_thread_t *t, int at_head)
{
    int target = find_target(t, KW_CPU_NONE);
    uint32_t c, home = KW_CPU_NONE, best_load = 0xFFFFFFFFu;

    if (target >= 0) {
        rq_add((uint32_t)target, t, at_head);
        resched_core((uint32_t)target);
        return;
    }
    /* Nobody can run it now. Wait on the core it last used (warm cache),
     * else on the allowed core with the shortest queue.
     * 지금은 실행할 수 있는 코어가 없다. 캐시에 데이터가 남아 있는 마지막 사용 코어에서 기다린다. 불가능하면 허용된 코어 중
     * 큐가 가장 짧은 곳에서 기다린다. */
#if KW_CFG_NUM_CORES == 1
    (void)c;
    (void)best_load;
    home = 0;
#else
    c = t->last_cpu;
    if (c != KW_CPU_NONE && (t->affinity & (1u << c)) && kw_cpus[c].online) {
        home = c;
    } else {
        for (c = 0; c < KW_CFG_NUM_CORES; c++) {
            uint32_t load;
            if (!(t->affinity & (1u << c)))
                continue;
            load = kw_cpus[c].nr_ready + (kw_cpus[c].online ? 0u : 0x10000u);
            if (load < best_load) {
                best_load = load;
                home = c;
            }
        }
    }
#endif
    rq_add_fair(home, t, at_head);
}

#if KW_CFG_NUM_CORES == 1               /* no other queue to pull from, no other core to push to
                                         * 가져올 다른 큐도 보낼 다른 코어도 없다 */
#define steal(core, limit, equal_ok) ((kw_thread_t *)NULL)
#define push_waiting(core)           ((void)0)
#else
/* Pull: the most urgent thread in another core's queue that `core` may run
 * and whose priority beats `limit` (or equals it, if equal_ok).
 * 다른 코어의 큐에서 `core`가 실행할 수 있고 우선순위가 `limit`보다 높은 스레드 중 가장 우선순위가 높은 것을 가져온다.
 * equal_ok이면 같은 우선순위도 허용한다. */
static kw_thread_t *steal(uint32_t core, uint32_t limit, int equal_ok)
{
    kw_thread_t *best = NULL;
    uint32_t c;

    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        const struct kw_cpu *cpu = kw_cpu_ptr(c);
        uint32_t map = cpu->ready_map;
        kw_thread_t *top;
        int found = 0;

        if (c == core)
            continue;
        top = rq_best(cpu);
        while (map && !found) {
            uint32_t p = (uint32_t)__builtin_ctz(map);
            const kw_node_t *n;
            if (p > limit || (p == limit && !equal_ok) ||
                (best && p >= best->prio))
                break;
            for (n = cpu->ready_q[p].next; n != &cpu->ready_q[p]; n = n->next) {
                kw_thread_t *t = KW_CONTAINER(n, kw_thread_t, node);
                if (cpu->urgent == t || !(t->affinity & (1u << core)))
                    continue;
                /* Its own core was already told to run it: leave it.
                 * 소속 코어에 이미 실행 요청을 보냈으므로 그대로 둔다. */
                if (t == top && cpu->online && cpu->resched &&
                    (kw_cpu_current(cpu)->state != KW_ST_RUNNING ||
                     kw_cpu_current(cpu)->prio > p))
                    continue;
                best = t;
                found = 1;
                break;
            }
            map &= ~(1u << p);
        }
    }
    return best;
}

/* Push: threads left waiting in this core's queue move to any other core
 * that can run them now. Bounded work per call. It only saves time: a core
 * that gets free looks in all queues itself, steal().
 * 이 코어의 큐에서 계속 기다리는 스레드를 지금 실행할 수 있는 다른 코어로 보낸다. 호출당 작업량에 상한이 있다. 코어가 비면
 * steal()로 모든 큐를 직접 확인하므로 시간을 절약하기 위한 처리다. */
static void push_waiting(uint32_t core)
{
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    uint32_t map = cpu->ready_map;
    uint32_t tries = KW_CFG_NUM_CORES;

    while (map && tries) {
        uint32_t p = (uint32_t)__builtin_ctz(map);
        kw_node_t *n = cpu->ready_q[p].next;
        while (n != &cpu->ready_q[p] && tries) {
            kw_thread_t *t = KW_CONTAINER(n, kw_thread_t, node);
            int target;
            n = n->next;
            tries--;
            target = find_target(t, core);
            if (target < 0)
                continue;
            ready_remove(t);
            rq_add((uint32_t)target, t, 0);
            resched_core((uint32_t)target);
        }
        map &= ~(1u << p);
    }
}
#endif

#if KW_CFG_TIME_SLICE_TICKS > 0
/* Is a thread of exactly this priority, runnable on `core`, waiting in
 * some other core's queue? Used to share time across cores fairly.
 * 다른 코어의 큐에 정확히 이 우선순위이면서 `core`에서 실행할 수 있는 스레드가 기다리는지 확인한다. 코어 간에 실행 시간을
 * 공평하게 나눌 때 쓴다. */
static int equal_waiter_elsewhere(uint32_t core, uint32_t prio)
{
#if KW_CFG_NUM_CORES == 1
    (void)core;
    (void)prio;
    return 0;
#else
    uint32_t c;
    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        const struct kw_cpu *cpu = kw_cpu_ptr(c);
        const kw_node_t *n;
        if (c == core || !(cpu->ready_map & (1u << prio)))
            continue;
        for (n = cpu->ready_q[prio].next; n != &cpu->ready_q[prio]; n = n->next)
            if (KW_CONTAINER(n, kw_thread_t, node)->affinity & (1u << core))
                return 1;
    }
    return 0;
#endif
}
#endif

#else
#define steal(core, limit, equal_ok) ((kw_thread_t *)NULL)
#define push_waiting(core)           ((void)0)
#define equal_waiter_elsewhere(c, p) 0

/* Rotate ties so short-lived runnable sets (e.g. workers that immediately
 * wait for a notification) do not all land on the first idle CPU.
 * 생성 직후 대기하는 스레드도 첫 유휴 코어에 몰리지 않도록 동률이면 순서대로 배치한다. */
#if KW_CFG_NUM_CORES > 1
static uint32_t place_next, place_boot;

static uint8_t place(uint32_t allowed)
{
    uint32_t i, c = place_next, best = 0, min = UINT32_MAX;

    /* Firmware may create threads after discovering which CPUs started.
     * 응답한 코어를 확인한 뒤에도 스케줄러 시작 전까지 새 스레드를 만들 수 있다. */
    if (!kw_cpus[0].online && (allowed & place_boot))
        allowed &= place_boot;
    if (!(allowed & (allowed - 1u)))
        return (uint8_t)__builtin_ctz(allowed);
    for (i = 0; i < KW_CFG_NUM_CORES; ++i) {
        const struct kw_cpu *cpu = &kw_cpus[c];
        if (allowed & KW_CORE(c)) {
            uint32_t load = cpu->nr_ready + (kw_cpu_current(cpu) != &cpu->idle);
            if (!cpu->online && kw_cpus[0].online)
                load |= 0x80000000u;
            if (load < min) {
                min = load;
                best = c;
                if (!load)
                    break;
            }
        }
        if (++c == KW_CFG_NUM_CORES)
            c = 0;
    }
    return (uint8_t)best;
}

/* Commit a successful choice only. A failed self-move leaves the cursor alone.
 * 배정이 성공한 뒤에만 다음 배정 순서를 바꾼다. */
static void pin(kw_thread_t *t, uint8_t home)
{
    t->rq = home;
    if (t->affinity & (t->affinity - 1u))
        place_next = home + 1u == KW_CFG_NUM_CORES ? 0 : home + 1u;
}

void kw_sched_boot_mask(uint32_t started)
{
    kw_node_t *n;

    place_boot = started;
    /* Before CPU 0 goes online the other cores are waiting at the boot gate.
     * 코어 0이 가동되기 전으로, 다른 코어는 아직 부팅 게이트에서 기다린다. */
    for (n = kw_all_threads.next; n != &kw_all_threads; n = n->next) {
        kw_thread_t *t = KW_CONTAINER(n, kw_thread_t, all_node);
        uint32_t allowed = t->affinity & started;
        if (!allowed || (started & KW_CORE(t->rq)))
            continue;
        if (t->state == KW_ST_READY)
            ready_remove(t);
        pin(t, place(allowed));
        if (t->state == KW_ST_READY)
            rq_add(t->rq, t, 0);
    }
}
#else
#define place(allowed) 0u
#define pin(t, home) ((t)->rq = (home))
#endif

static void enqueue_ready(kw_thread_t *t, int at_head)
{
    struct kw_cpu *cpu = kw_cpu_ptr(t->rq);
    rq_add(t->rq, t, at_head);
    /* Requeuing the displaced thread must not immediately pend a second
     * switch before its urgent replacement executes.
     * 선점된 스레드를 다시 넣을 때 긴급 실행 직전 전환을 또 요청하지 않는다. */
    if (cpu->online && !cpu->resched && !cpu->urgent_left &&
        !kw_cpu_current(cpu)->sched_lock && t->prio < kw_cpu_current(cpu)->prio)
        resched_core(t->rq);
}
#endif

static void make_ready(kw_thread_t *t)
{
    if (t->suspend_req) {
        /* Park it. If it is still live on a CPU, that CPU switches it out.
         * 실행을 멈춰 둔다. 아직 CPU에서 실행 중이면 그 CPU가 다른 스레드로 전환한다. */
        t->state = KW_ST_SUSPENDED;
        return;
    }
    if (t->cpu != KW_CPU_NONE) {
        /* Still live on a CPU (its switch-out has not happened yet).
         * 아직 CPU에서 실행 중이다. 다른 스레드로 전환하기 전이다. */
        t->state = KW_ST_RUNNING;
        return;
    }
    t->state = KW_ST_READY;
    enqueue_ready(t, 0);
}

static void set_eff_prio(kw_thread_t *t, uint8_t prio)
{
    uint8_t old = t->prio;
    if (old == prio)
        return;
    if (t->state == KW_ST_READY) {
        ready_remove(t);
        t->prio = prio;
        enqueue_ready(t, 0);
        return;
    }
    t->prio = prio;
    if (t->state == KW_ST_BLOCKED && t->waitq) {
        kw_list_t *q = t->waitq;
        kw_node_t *n;
        kw_list_remove(&t->node);
        for (n = q->next; n != q; n = n->next)
            if (KW_CONTAINER(n, kw_thread_t, node)->prio > prio)
                break;
        kw_list_insert_before(n, &t->node);
    }
    if (t->cpu != KW_CPU_NONE && prio > old)
        resched_core(t->cpu);   /* lowered: someone else may deserve the CPU
                                 * 우선순위가 낮아져 다른 스레드에 CPU를 넘겨야 할 수 있다 */
}

void kw_prio_update(kw_thread_t *t)
{
    for (;;) {
        uint8_t p = t->base_prio;
        kw_mutex_t *m;
        for (m = t->owned; m; m = m->next_owned) {
            kw_thread_t *w = kw_waitq_first(&m->waitq);
            if (w && w->prio < p)
                p = w->prio;
        }
        if (p == t->prio)
            break;
        set_eff_prio(t, p);
        if (!t->blocked_on || !t->blocked_on->owner)
            break;
        t = t->blocked_on->owner;
    }
}

/* ---- timeouts ----------------------------------------------------------
 * 타임아웃 */
/* The earliest deadline changed: tell the tick fast path and the alarm.
 * 가장 이른 기한이 바뀌었으므로 tick의 빠른 경로와 알람에 알린다. */
static void alarm_update(void)
{
#if KW_CFG_TICKLESS
    kw_tick_t d = KW_TICK_NEVER, soon = cur_time() + 0x7FFFFFFFu;
    uint32_t hint = (uint32_t)soon;     /* nothing before: a later deadline would look like the past in 32 bits
                                         * 그전에는 없다. 더 먼 기한은 32비트로 보면 과거처럼 보인다. */

    if (!kw_list_empty(&timeouts)) {
        d = KW_CONTAINER(timeouts.next, struct kw_timeout, node)->deadline;
        if (d < soon)
            hint = (uint32_t)d;
    }
    kw_arch_store(&expire_hint, hint);
    kw_arch_alarm_set(d);
#endif
}

static void timeout_add(struct kw_timeout *to, kw_tick_t deadline)
{
    kw_node_t *n;
    to->deadline = deadline;
    to->active = 1;
    for (n = timeouts.next; n != &timeouts; n = n->next)
        if (KW_CONTAINER(n, struct kw_timeout, node)->deadline > deadline)
            break;
    kw_list_insert_before(n, &to->node);
    if (timeouts.next == &to->node)
        alarm_update();
}

static void timeout_cancel(struct kw_timeout *to)
{
    if (to->active) {
        int was_first = (timeouts.next == &to->node);
        kw_list_remove(&to->node);
        to->active = 0;
        if (was_first)
            alarm_update();
    }
}

/* ---- blocking ----------------------------------------------------------
 * 대기 처리 */
kw_tick_t kw_now_locked(void) { return cur_time(); }

void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t deadline)
{
    kw_thread_t *cur = kw_current();

    if (cur->state == KW_ST_DEAD) {     /* kw_thread_abort() on another core got in first
                                         * 다른 코어의 kw_thread_abort()가 먼저 실행됐다 */
        kw_arch_pend_switch();          /* leave at the unlock, whether or not its IPI is here
                                         * IPI 도착 여부와 관계없이 잠금을 풀 때 코어를 떠난다 */
        return;
    }
    /* A wake may win the race with the switch. End the grant here either way.
     * 문맥을 바꾸기 전에 다시 깨어나더라도 대기 시점에 긴급 실행을 끝낸다. */
    kw_cpu_ptr(cur->cpu)->urgent_left = 0;
    cur->state = KW_ST_BLOCKED;
    cur->waitq = q;
    if (q) {
        kw_node_t *n;
        for (n = q->next; n != q; n = n->next)
            if (KW_CONTAINER(n, kw_thread_t, node)->prio > cur->prio)
                break;
        kw_list_insert_before(n, &cur->node);
    }
    if (timed)
        timeout_add(&cur->timeout, deadline);
    resched_core(kw_arch_core_id());
}

void kw_wait_prepare(kw_list_t *q, uint32_t timeout)
{
    kw_wait_prepare_abs(q, timeout != KW_FOREVER, cur_time() + timeout);
}

/* No switch can happen. KW_EISR also for a thread that was ended meanwhile: it goes when it unmasks, and got nothing.
 * 전환할 수 없다. 그사이에 종료된 스레드도 KW_EISR을 받는다. 아무것도 얻지 못했고 마스크를 풀 때 종료되기 때문이다. */
KW_SLOW int undo_wait(kw_key_t key, kw_thread_t *cur)
{
    if (cur->state == KW_ST_BLOCKED)
        kw_unblock(cur, KW_EISR);
    kw_unlock(key);
    return KW_EISR;
}

int kw_wait_commit(kw_key_t key)
{
    kw_thread_t *cur = kw_current();
    if (!KW_ARCH_KEY_UNMASKED(key))
        return undo_wait(key, cur);
    kw_unlock(key);             /* the context switch happens here / 여기서 문맥을 전환한다 */
    return cur->wait_result;
}

int kw_wait_block(kw_key_t *key, kw_spinlock_t *l, uint32_t *nwait)
{
    kw_thread_t *cur = kw_current();
    int r;

    /* Set until this thread is back under the kernel lock: an abort takes it out of nwait
     * (thread_reap()), and kw_thread_scan_range() sees that it will come back to the object.
     * 스레드가 다시 커널 잠금을 잡을 때까지 설정해 둔다. 강제 종료 시 nwait에서 빼고(thread_reap()), kw_thread_scan_range()는
     * 해당 스레드가 객체에 다시 접근할 것을 알 수 있다. */
    cur->wait_counter = nwait;
    if (l)
        kw_raw_unlock(l);
    r = kw_wait_commit(*key);
    *key = kw_lock();
    cur->wait_counter = NULL;   /* the caller lowers *nwait itself, in this hold
                                 * 이번에 잠금을 잡고 있는 동안 호출자가 직접 *nwait를 줄인다 */
    return r;
}

int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait)
{
    int r = kw_wait_block(&key, l, nwait);

    kw_nwait_dec(nwait);        /* the last access to the object / 객체에 대한 마지막 접근 */
    kw_unlock(key);
    return r;
}

/* Take a thread off the queue on which it waits (t->waitq) without what it waits for. Whoever it held back or urged on
 * learns it here and not when the thread runs next: that can be long after, or never.
 * 기다리던 것을 주지 않고 해당 스레드를 대기 큐(t->waitq)에서 제거한다. 이 스레드가 막고 있거나 우선순위를 올려 준 대상에는
 * 지금 알린다. 다음에 스레드가 실행될 때까지 기다리면 한참 뒤가 되거나 아예 실행되지 않을 수 있다. */
KW_SLOW void leave_queue(kw_thread_t *t)
{
    kw_list_t *q = t->waitq;
    kw_mutex_t *m = t->blocked_on;

    kw_list_remove(&t->node);
    t->waitq = NULL;
    t->blocked_on = NULL;
    if (m) {
        kw_mutex_waiter_left(m);
    } else if (t->wait_opt == KW_WAIT_WRITER) {
        t->wait_opt = 0;
        kw_rwlock_writer_left(KW_CONTAINER(q, kw_rwlock_t, wq));
    }
}

void kw_unblock(kw_thread_t *t, int result)
{
    if (t->waitq) {
        if (result != KW_OK) {
            leave_queue(t);
        } else {
            kw_list_remove(&t->node);
            t->waitq = NULL;
            t->blocked_on = NULL;
        }
    }
    timeout_cancel(&t->timeout);
    t->wait_result = result;
    make_ready(t);
}

/* A dead thread is off every CPU: take it out of the objects it was waiting on,
 * forget it and release its joiners. Not earlier: until it has left its core
 * it may still be on its way into a wait.
 * 종료된 스레드가 모든 CPU에서 내려왔다. 기다리던 객체에서 빼고 스레드 기록을 지운 다음 종료 대기자를 풀어 준다. 코어에서
 * 내려오기 전에는 대기를 시작하는 중일 수 있어 더 일찍 처리하면 안 된다. */
static void thread_reap(kw_thread_t *t)
{
    kw_poll_cancel(t);
    if (t->wait_counter) {
        kw_nwait_dec(t->wait_counter);
        t->wait_counter = NULL;
    }
    kw_list_remove(&t->all_node);
#if KW_CFG_LOG_LEVEL > 0
    kw_log_thread_gone(t);              /* before a joiner uses the object for something else
                                         * 종료 대기자가 객체를 다른 용도로 쓰기 전에 처리한다 */
#endif
    while (!kw_list_empty(&t->joinq))
        kw_unblock(kw_waitq_first(&t->joinq), KW_OK);
}

#define ABORT_LATER (KW_CFG_MODULES || KW_CFG_NUM_CORES > 1)
#if ABORT_LATER
static void abort_locked(kw_thread_t *t);

/* `cur`, the thread that runs on this core, is dead or is to go. Its context is saved, so it is not inside a mutex call and
 * its count is right. With a mutex in its hands or a cross-core call under way it stays until kw_mutex_unlock() or the end
 * of the call.
 * 이 코어에서 실행 중인 스레드 `cur`가 이미 종료됐거나 종료해야 한다. 문맥이 저장됐으므로 mutex 호출 안에 있지 않고 개수도
 * 정확하다. mutex를 잡고 있거나 코어 간 호출 중이면 kw_mutex_unlock()이나 해당 호출 종료까지 남는다. */
KW_SLOW void end_if_due(kw_thread_t *cur)
{
    if (kw_smp_calling(cur)) {
        if (cur->state == KW_ST_DEAD) {     /* an abort from another core met it on its way into the call: take it back
                                             * 호출 진입 중 다른 코어의 강제 종료 요청을 받았으므로 종료 상태를 되돌린다 */
            cur->state = KW_ST_RUNNING;
            cur->abort_req |= KW_ABORT_NO_CALL;
        }
    } else if (cur->abort_req && (!cur->mutexes || (cur->abort_req & KW_ABORT_NO_CALL))) {
        abort_locked(cur);
    }
}
#endif

/* ---- context switch ----------------------------------------------------
 * 문맥 전환 */
/* Called by the port with the outgoing context fully saved at `sp`.
 * Returns the context to resume on this core.
 * 포트가 나가는 스레드의 문맥을 `sp`에 모두 저장하고 호출한다. 이 코어에서 재개할 문맥을 반환한다. */
KW_USED void *kw_sched_swap(void *sp)
{
    kw_key_t key = kw_lock();
    uint32_t core = kw_arch_core_id();
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    kw_thread_t *cur = kw_cpu_current(cpu);
    kw_thread_t *idle = &cpu->idle;
    kw_thread_t *next;
    void *ret;
    int cur_ok;

    cur->sp = sp;
#if KW_IPI_PACKETS
    if (cpu->ipi_deferred) {
        cpu->resched = 1;       /* this core is already choosing a thread / 이 코어는 이미 다음 스레드를 고르는 중이다 */
        kw_ipi_drain(core);
    }
#endif
    cpu->resched = 0;
    account(cpu, cur);
    if (cur->stack_base && cur->stack_base[0] != KW_STACK_MAGIC)
        kw_fatal_hook(1, cur);
#if ABORT_LATER
    if (cur->state == KW_ST_DEAD || cur->abort_req)
        end_if_due(cur);
#endif

    /* May the current thread keep this core? Not if it stopped running or
     * was migrated away from this core.
     * 현재 스레드가 이 코어를 계속 쓸 수 있는지 확인한다. 실행을 멈췄거나 다른 코어로 이동했으면 불가능하다. */
    cur_ok = cur->state == KW_ST_RUNNING;
#if KW_CFG_NUM_CORES > 1
#if KW_CFG_SMP_AUTO_MIGRATE
    cur_ok = cur_ok && (cur->affinity & KW_CORE(core));
#else
    cur_ok = cur_ok && cur->rq == core;
#endif
#endif
    if (!cur_ok || cur->yield_req)
        cpu->urgent_left = 0;
#ifdef kw_board_time_us32
    if (cpu->urgent_left && kw_board_time_us32() - cpu->urgent_start >= 2000u) {
        cpu->urgent_left = 0;
        cur->yield_req = 1;
    }
#endif
    if ((cur_ok && cur != idle && cur->sched_lock) || cpu->urgent_left) {
        next = cur;                     /* preemption is locked out / 선점이 금지된 상태다 */
    } else if (cpu->urgent) {
        next = cpu->urgent;             /* ready_remove consumes it / ready_remove에서 예약을 소비한다 */
        cpu->urgent_left = KW_CFG_TICK_HZ / 500u;
    } else {
        kw_thread_t *own = rq_best(cpu), *pulled;

        /* First choose between the current thread and this core's queue.
         * 먼저 현재 스레드와 이 코어의 큐 중에서 선택한다. */
        if (!cur_ok)
            next = own ? own : idle;
        else if (!own)
            next = cur;
        else if (cur != idle &&
                 (own->prio > cur->prio ||
                  (own->prio == cur->prio && !cur->yield_req)))
            next = cur;
        else
            next = own;
        /* Then pull anything more urgent from the other cores. A thread
         * whose time slice ended also gives way to an equal waiting there.
         * 다음으로 다른 코어에서 더 높은 우선순위의 스레드를 가져온다. 시간 할당량을 다 쓴 스레드는 다른 코어에서 기다리는
         * 같은 우선순위의 스레드에도 양보한다. */
        pulled = steal(core, next->prio,
                       next == cur && cur != idle && cur->yield_req);
        if (pulled)
            next = pulled;
    }

    if (next != cur) {
        int requeue = (cur != idle && cur->state == KW_ST_RUNNING);
        int at_head = 1;                /* preempted: keeps its turn / 선점됐으므로 차례를 유지한다 */

        if (requeue && cur->yield_req) { /* slice used up or yielded / 시간 할당량을 다 썼거나 양보했다 */
            cur->slice_left = KW_CFG_TIME_SLICE_TICKS;
            at_head = 0;
        }
        if (cur != idle)
            cur->cpu = KW_CPU_NONE;
        if (next != idle)
            ready_remove(next);
        next->state = KW_ST_RUNNING;
        next->cpu = (uint8_t)core;
        next->switches++;
#if KW_CFG_NUM_CORES > 1
        if (next->last_cpu != core && next->last_cpu != KW_CPU_NONE)
            next->migrations++;
#endif
        next->last_cpu = (uint8_t)core;
        kw_cpu_current(cpu) = next;
        cpu->switches++;
#ifdef KW_ARCH_SWITCH_HOOK
        KW_ARCH_SWITCH_HOOK(next);      /* e.g. move the MPU stack guard / 예를 들어 MPU 스택 가드를 옮긴다 */
#endif
        if (requeue) {
            /* Queued only now that this core shows what it runs next, so
             * the displaced thread can go straight to a core that is free.
             * 이 코어에서 다음에 실행할 스레드가 정해진 지금 큐에 넣어야 밀려난 스레드가 빈 코어로 바로 갈 수 있다. */
            cur->state = KW_ST_READY;
            enqueue_ready(cur, at_head);
        }
        if (cur->state == KW_ST_DEAD)
            thread_reap(cur);   /* its context is no longer in use / 더 이상 문맥을 사용하지 않는다 */
    }
    cur->yield_req = 0;
    push_waiting(core);
    ret = next->sp;
#ifdef kw_board_time_us32
    /* Start once, after the queue work. A later PendSV that keeps the same
     * thread may check the deadline but cannot reset it.
     * 큐 정리를 마치고 한 번만 시작한다. 같은 스레드를 유지할 때 연장하지 않는다. */
    if (next != cur && cpu->urgent_left)
        cpu->urgent_start = kw_board_time_us32();
#endif
#ifdef KW_ARCH_TICK_PENDING
    if (next != cur)
        cpu->tick_before_dispatch = KW_ARCH_TICK_PENDING();
#endif
    kw_unlock(key);
    return ret;
}

/* ---- tick --------------------------------------------------------------
 * tick 처리 */
#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
static uint32_t running_cbs;    /* timer callbacks that are executing now, on any core (kernel lock)
                                 * 현재 어느 코어에서든 실행 중인 타이머 콜백(커널 잠금으로 보호) */
#endif

/* Kernel lock held. A waiter of kw_timer_status_sync() gets the count here and does not come back to the
 * timer, which may be gone when the waiter runs. The first one takes the count, the others get 0.
 * 커널 잠금을 잡은 상태다. kw_timer_status_sync()의 대기자는 여기서 횟수를 받아 더 이상 타이머에 접근하지 않는다. 대기자가
 * 실행될 때는 타이머가 사라졌을 수 있다. 첫 대기자는 횟수를 받고 나머지는 0을 받는다. */
static void timer_wake(kw_timer_t *tm)
{
    while (!kw_list_empty(&tm->waitq)) {
        kw_thread_t *w = kw_waitq_first(&tm->waitq);
        w->wait_data = (void *)(uintptr_t)tm->status;
        tm->status = 0;
        kw_unblock(w, KW_OK);
    }
}

/* Move time forward by n ticks, expiring timeouts in deadline order.
 * 시간을 n tick만큼 전진시키면서 기한순으로 타임아웃을 처리한다. */
static kw_key_t advance_locked(kw_key_t key, uint32_t n)
{
    kw_tick_t target = kw_now + n;

    while (!kw_list_empty(&timeouts)) {
        struct kw_timeout *to =
            KW_CONTAINER(timeouts.next, struct kw_timeout, node);
        if (to->deadline > target)
            break;
        if (to->deadline > kw_now)
            set_now(to->deadline);
        kw_list_remove(&to->node);
        to->active = 0;
        if (to->kind == KW_TO_THREAD) {
            kw_unblock(KW_CONTAINER(to, kw_thread_t, timeout), KW_ETIMEOUT);
        } else {
            kw_timer_t *tm = KW_CONTAINER(to, kw_timer_t, to);
            void (*cb)(void *) = tm->cb;
            void *arg = tm->arg;
            tm->status++;
            timer_wake(tm);
            if (tm->period)
                timeout_add(to, to->deadline + tm->period);
            if (cb && to->kind == KW_TO_TIMER_LOCKED) {
                cb(arg);
            } else if (cb) {
#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
                running_cbs++;
#endif
                kw_unlock(key);
                cb(arg);                /* callbacks run without the lock / 잠금을 풀고 콜백을 실행한다 */
                key = kw_lock();
#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
                running_cbs--;
#endif
            }
        }
    }
    if (target > kw_now)                /* a callback may have let others go further
                                         * 콜백이 실행되는 사이 다른 코어가 시간을 더 진행했을 수 있다 */
        set_now(target);
    alarm_update();
    return key;
}

#if KW_CFG_TICKLESS
/* Process every timeout that is due according to the shared clock.
 * 공유 시계 기준으로 기한이 된 모든 타임아웃을 처리한다. */
static kw_key_t expire_locked(kw_key_t key)
{
    kw_tick_t t = kw_arch_clock_ticks();
    while (t > kw_now) {
        kw_tick_t d = t - kw_now;
        key = advance_locked(key, d > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)d);
    }
    return key;
}
#endif

void kw_tick_advance(uint32_t n)
{
    kw_key_t key;
#if KW_CFG_TICKLESS
    kw_arch_clock_skip(n);      /* time is the clock's: move the clock / 시계가 시간을 결정하므로 시계를 전진시킨다 */
    key = kw_lock();
    key = expire_locked(key);
#else
    key = kw_lock();
    key = advance_locked(key, n);
#endif
    kw_unlock(key);
}

void kw_alarm_isr(void)
{
#if KW_CFG_TICKLESS
    kw_key_t key = kw_lock();
    key = expire_locked(key);
    kw_unlock(key);
#endif
}

uint64_t kw_time_us(void) { return kw_arch_time_us(); }

uint32_t kw_tick_next_timeout(void)
{
    kw_key_t key = kw_lock();
    uint32_t r = KW_FOREVER;
    if (!kw_list_empty(&timeouts)) {
        kw_tick_t d = KW_CONTAINER(timeouts.next, struct kw_timeout, node)->deadline;
        kw_tick_t now = cur_time();
        kw_tick_t diff = d > now ? d - now : 0;
        r = diff >= KW_FOREVER ? KW_FOREVER - 1u : (uint32_t)diff;
    }
    kw_unlock(key);
    return r;
}

uint64_t kw_uptime_ms(void)
{
    return kw_tick_get() * 1000u / KW_CFG_TICK_HZ;
}

void kw_busy_wait(uint32_t usec)
{
    const uint32_t most = 500000u;      /* the port multiplies by the clock in MHz: that fits 32 bits up to 8 GHz
                                         * 포트가 MHz 단위 클럭을 곱한다. 8 GHz까지는 32비트에 들어간다. */

    for (; usec > most; usec -= most)
        kw_arch_busy_wait(most);
    kw_arch_busy_wait(usec);
}

/* ---- interrupts, spinlocks, scheduler lock -----------------------------
 * 인터럽트, spinlock, 스케줄러 잠금 */
#if !KW_LOCKS_IN_PLACE                   /* else in kw/kw.h / 그 외에는 kw/kw.h에 있다 */
uint32_t kw_irq_lock(void) { return (uint32_t)kw_arch_irq_save(); }
void kw_irq_unlock(uint32_t key) { kw_arch_irq_restore((kw_key_t)key); }
int kw_is_in_isr(void) { return kw_arch_in_isr(); }

uint32_t kw_spin_lock(kw_spinlock_t *l)
{
    kw_key_t key = kw_arch_irq_save();
    kw_raw_lock(l);
    return (uint32_t)key;
}

void kw_spin_unlock(kw_spinlock_t *l, uint32_t key)
{
    kw_raw_unlock(l);
    kw_arch_irq_restore((kw_key_t)key);
}
#endif

void kw_sched_lock(void)
{
    kw_key_t key;
    if (kw_arch_in_isr())
        return;
    key = kw_lock();
    kw_current()->sched_lock++;
    kw_unlock(key);
}

void kw_sched_unlock(void)
{
    kw_key_t key;
    kw_thread_t *cur;
    if (kw_arch_in_isr())
        return;
    key = kw_lock();
    cur = kw_current();
    if (cur->sched_lock && --cur->sched_lock == 0)
        resched_core(kw_arch_core_id());    /* take any deferred preemption / 미뤄 둔 선점 요청을 처리한다 */
    kw_unlock(key);
}

/* A counter of ticks that only this core writes. Others read it under the kernel lock, in two halves: so the step that
 * changes both takes it.
 * 이 코어만 쓰는 tick 카운터다. 다른 코어는 커널 잠금을 잡고 두 부분으로 나눠 읽으므로 두 부분을 모두 바꾸는 단계에서만 잠금을
 * 잡는다. */
static void count_tick(kw_tick_t *n)
{
    if ((uint32_t)*n != 0xFFFFFFFFu) {
        ++*n;
    } else {
        kw_key_t key = kw_lock();

        ++*n;
        kw_unlock(key);
    }
}

/* Charge only ticks since dispatch. Even a stale interrupt must check the
 * deadline if a stalled CPU can read an independent clock.
 * 전환 뒤의 틱만 차감한다. 별도 시계가 있으면 밀린 틱에서도 만료를 확인한다. */
static void urgent_tick(struct kw_cpu *cpu, uint32_t core, int charge)
{
    kw_key_t key = kw_lock();
    if ((charge && !--cpu->urgent_left)
#ifdef kw_board_time_us32
        || kw_board_time_us32() - cpu->urgent_start >= 2000u
#endif
    ) {
        cpu->urgent_left = 0;
        kw_cpu_current(cpu)->yield_req = 1;
        resched_core(core);
    }
    kw_unlock(key);
}

/* Periodic tick, on every core that is running a thread. Written to stay
 * off the kernel lock: per-core counters are touched only by this core
 * (the scheduler cannot run on it while this handler does), and the lock is
 * taken only when a timeout is due or a time slice has ended.
 * 스레드를 실행하는 모든 코어의 주기적 tick이다. 커널 잠금을 되도록 피한다. 코어별 카운터는 이 코어만 접근하며 핸들러가
 * 실행되는 동안 이 코어에서는 스케줄러가 동작할 수 없다. 타임아웃 기한이 되거나 시간 할당량이 끝날 때만 잠금을 잡는다. */
static inline void tick_periods(uint32_t elapsed)
{
    uint32_t core = kw_arch_core_id();
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    kw_thread_t *cur;
    kw_key_t key;

#if KW_CFG_TICKLESS
    (void)elapsed;
    if ((int32_t)((uint32_t)kw_arch_clock_ticks() -
                  kw_atomic_get_relaxed(&expire_hint)) >= 0) {
        key = kw_lock();
        key = expire_locked(key);
        kw_unlock(key);
    }
#else
    if (core == KW_CFG_TICK_CORE && elapsed) {
        key = kw_lock();
        key = advance_locked(key, elapsed);
        kw_unlock(key);
    }
#endif

#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();                      /* on every core: one that never idles hands its records over here
                                         * 모든 코어에서 처리한다. 한 번도 쉬지 않는 코어는 여기서 기록을 넘긴다. */
#endif
#if KW_IPI_PACKETS && KW_IPI_LOCAL_TICK
    if (cpu->ipi_throttled && !--cpu->ipi_throttled)
        kw_ipi_hw_mask(0);
#endif
#ifdef KW_ARCH_TICK_PENDING
    /* A tick that predates dispatch cannot consume the new thread's slice.
     * Timeouts and IPI throttling above still advance, even under overload.
     * 전환 전에 발생한 틱은 새 스레드의 몫에서 빼지 않는다. 타임아웃과 IPI 제한은 처리한다. */
    if (cpu->tick_before_dispatch) {
        cpu->tick_before_dispatch = 0;
#ifdef kw_board_time_us32
        if (cpu->urgent_left)
            urgent_tick(cpu, core, 0);
#endif
        return;
    }
#endif
    cur = kw_cpu_current(cpu);
    count_tick(&cur->run_ticks);
    if (cur == &cpu->idle)
        return;
    count_tick(&cpu->busy_ticks);
    if (cpu->urgent_left) {
        urgent_tick(cpu, core, 1);
        return;
    }
#if KW_CFG_TIME_SLICE_TICKS > 0
    if (cur->slice_left)
        cur->slice_left--;
    if (cur->slice_left == 0) {
#if KW_LOCAL_RR
        /* With fixed placement only this queue can supply a peer. A later
         * enqueue takes its normal preemption path. Only the owner writes
         * stamp or local_cycles. Fold them into the 64-bit total under the
         * lock on a switch, a busy queue, or before the local sum wraps.
         * 고정 배치에서는 로컬 준비 큐가 비면 교대할 상대가 없다. 실행 시간은
         * 해당 코어만 집계하고 전환, 대기자 발생, 누적값 넘침 전에 합산한다. */
        if (!kw_atomic_get_relaxed(&cpu->ready_map)) {
            uint32_t now, cycles;

            key = kw_arch_irq_save();
            now = kw_arch_cycles_local();
            cycles = now - cpu->stamp;
            if (cycles <= UINT32_MAX - cpu->local_cycles) {
                cpu->stamp = now;
                kw_arch_store(&cpu->local_cycles, cpu->local_cycles + cycles);
                cur->slice_left = KW_CFG_TIME_SLICE_TICKS;
                kw_arch_irq_restore(key);
                return;
            }
            kw_arch_irq_restore(key);
        }
#endif
        key = kw_lock();
        if (kw_cpu_current(cpu) == cur && cur->state == KW_ST_RUNNING) {
            account(cpu, cur);
            cur->slice_left = KW_CFG_TIME_SLICE_TICKS;
            if (!kw_list_empty(&cpu->ready_q[cur->prio]) ||
                equal_waiter_elsewhere(core, cur->prio)) {
                cur->yield_req = 1;
                resched_core(core);
            }
        }
        kw_unlock(key);
    }
#endif
}

void kw_tick_isr(void)
{
    tick_periods(1);
}

#ifdef KW_ARCH_TICK_STAMP
/* One local interrupt, possibly several periods of global time. Acquire the
 * timekeeper's lock once, and never charge the missed periods to one thread.
 * 로컬 인터럽트 한 번에 밀린 전역 틱을 한 번의 잠금으로 처리한다. */
void kw_tick_catch_up(uint32_t elapsed)
{
    tick_periods(elapsed);
}
#endif

/* Lock-free: safe from any context, on any core.
 * 잠금이 없어 모든 코어의 모든 환경에서 안전하다. */
kw_tick_t kw_tick_get(void)
{
    KW_ARCH_POLL();
#if KW_CFG_TICKLESS
    return kw_arch_clock_ticks();
#else
    kw_tick_t now;
    uint32_t seq;
    do {
        seq = kw_atomic_get_relaxed(&now_seq);
        kw_smp_mb();
        now = kw_now;
        kw_smp_mb();
    } while ((seq & 1u) || seq != kw_atomic_get_relaxed(&now_seq));
    return now;
#endif
}

/* ---- kernel start ------------------------------------------------------
 * 커널 시작 */
void kw_kernel_init(void)
{
    uint32_t i;

#if KW_CFG_NUM_CORES > 1 && KW_CFG_KLOCK_FAIR
    klock_next = klock_serving = 0;
#elif KW_CFG_NUM_CORES > 1
    klock = 0;
#endif
#if KW_CFG_LOCK_DEBUG
    kw_klock_owner = 0;
#endif
    kw_lock_stat = 0;
    kw_now = 0;
    now_seq = 0;
    kw_list_init(&timeouts);
    kw_list_init(&kw_all_threads);
#if KW_CFG_NUM_CORES > 1 && !KW_CFG_SMP_AUTO_MIGRATE
    place_next = 0;
    place_boot = KW_CORE_MASK_ALL;
#endif
    kw_smp_init();
    for (i = 0; i < KW_CFG_NUM_CORES; i++) {
        struct kw_cpu *cpu = kw_cpu_ptr(i);
        kw_thread_t *idle = &cpu->idle;
        uint32_t p;
        for (p = 0; p < KW_CFG_PRIO_LEVELS; p++)
            kw_list_init(&cpu->ready_q[p]);
        cpu->ready_map = 0;
        cpu->nr_ready = 0;
        cpu->busy_ticks = 0;
        cpu->stamp = 0;
#if KW_LOCAL_RR
        cpu->local_cycles = 0;
#endif
        idle->run_cycles = 0;
        idle->wait_counter = NULL;
        idle->notify_wait = 0;
        cpu->urgent = NULL;
        cpu->urgent_left = 0;
#ifdef KW_ARCH_TICK_PENDING
        cpu->tick_before_dispatch = 0;
#endif
        cpu->online = 0;
        cpu->resched = 0;
        cpu->switches = 0;
        kw_cpu_current(cpu) = idle;
        idle->suspend_req = 0;
        idle->sched_lock = 0;
        idle->abort_req = 0;
        idle->mutexes = 0;
        idle->user_data = NULL;
        idle->poll_ev = NULL;
        idle->poll_n = 0;
        idle->rq = idle->last_cpu = (uint8_t)i;
        idle->switches = 0;
        idle->migrations = 0;
        idle->run_ticks = 0;
        kw_list_init(&idle->joinq);
        kw_list_init(&idle->all_node);
        idle->name = "idle";
        idle->prio = idle->base_prio = KW_PRIO_IDLE;
        idle->state = KW_ST_RUNNING;
        idle->cpu = (uint8_t)i;
        idle->affinity = 1u << i;
        idle->stack_base = NULL;
        idle->waitq = NULL;
        idle->owned = NULL;
        idle->blocked_on = NULL;
        idle->yield_req = 0;
        idle->timeout.active = 0;
        kw_list_init(&idle->node);
    }
#if KW_CFG_SYS_HEAP
    kw_sys_heap_init();
#endif
}

void kw_kernel_start(void)
{
    struct kw_cpu *cpu;

#if KW_CFG_NUM_CORES > 1
    /* The boot core first. Until it is online kw_cores_online() is 0, which is how the architecture
     * tells boot context from threads, and no thread runs while core 0 is still in main().
     * 부트 코어가 먼저다. 온라인이 되기 전까지 kw_cores_online()은 0이라 아키텍처에서 부팅 문맥과 스레드를 구별할 수 있다.
     * 코어 0이 main()에 있는 동안에는 어떤 스레드도 실행되지 않는다. */
    if (kw_arch_core_id() != 0u)
        while (!*(volatile uint8_t *)&kw_cpus[0].online)
            kw_arch_cpu_relax();
#endif
#if defined(kw_soc_clock_start) && (KW_CFG_TICKLESS || KW_CFG_TICK_FROM_SYSTIMER)
    /* No core schedules yet, so nobody reads the clock while it starts.
     * 아직 어느 코어도 스케줄링하지 않으므로 시계를 시작하는 도중에 아무도 시계를 읽지 않는다. */
    if (kw_arch_core_id() == 0u)
        kw_soc_clock_start();
#endif
    /* Interrupts stay masked until the port has set up the idle context.
     * 포트가 유휴 문맥을 준비할 때까지 인터럽트를 막아 둔다. */
    (void)kw_lock();
    cpu = kw_cpu_ptr(kw_arch_core_id());
    kw_cpu_current(cpu) = &cpu->idle;
#if KW_IPI_PACKETS
    /* The mailbox holds the level until this core enables its NVIC input in kw_arch_start().
     * kw_arch_start()에서 이 코어의 NVIC 입력을 켤 때까지 메일박스가 신호를 유지한다. */
    kw_ipi_hw_ready();
#endif
    cpu->online = 1;
    cpu->resched = 1;
    kw_arch_pend_switch();      /* pick up ready threads right after start / 시작 직후 준비된 스레드를 실행한다 */
    klock_drop();               /* interrupts stay masked / 인터럽트를 계속 막아 둔다 */
    kw_arch_start(&cpu->idle);  /* never returns / 반환하지 않는다 */
}

KW_USED void kw_idle_loop(void)
{
    for (;;) {
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_TICKLESS
        kw_log_kick();                  /* tickless: kw_arch_idle() does it, with interrupts masked before it sleeps
                                         * tickless에서는 kw_arch_idle()이 잠들기 전에 인터럽트를 막고 처리한다 */
#endif
        kw_arch_idle();
    }
}

/* ---- threads -----------------------------------------------------------
 * 스레드 */
void kw_thread_trampoline(kw_thread_t *t)
{
    t->entry(t->arg);
    kw_thread_exit();
}

int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *),
                     void *arg, void *stack, uint32_t stack_size, uint8_t prio,
                     uint32_t affinity)
{
    uint32_t words = stack_size / sizeof(uint32_t);
    uint32_t i;
    kw_key_t key;

    if (!t || !entry || !stack || words < KW_ARCH_STACK_MIN_WORDS || prio >= KW_CFG_PRIO_LEVELS ||
        ((uintptr_t)stack & (sizeof(uint32_t) - 1)))
        return KW_EINVAL;
    affinity &= KW_CORE_MASK_ALL;
    if (!affinity)
        return KW_EINVAL;

    t->name = name;
    t->entry = entry;
    t->arg = arg;
    t->stack_base = (uint32_t *)stack;
    t->stack_size = words * (uint32_t)sizeof(uint32_t);
    for (i = 0; i < words; i++)
        t->stack_base[i] = KW_STACK_FILL;
    t->stack_base[0] = KW_STACK_MAGIC;
    t->affinity = affinity;
    t->prio = t->base_prio = prio;
    t->cpu = KW_CPU_NONE;
    t->yield_req = 0;
    t->slice_left = KW_CFG_TIME_SLICE_TICKS;
    t->waitq = NULL;
    t->blocked_on = NULL;
    t->owned = NULL;
    t->wait_result = KW_OK;
    t->timeout.active = 0;
    t->timeout.kind = KW_TO_THREAD;
    t->suspend_req = 0;
    t->wait_counter = NULL;
    t->run_cycles = 0;
    t->notify_wait = 0;
    t->notify_bits = 0;
    t->sched_lock = 0;
    t->abort_req = 0;
    t->mutexes = 0;
    t->user_data = NULL;
    t->poll_ev = NULL;
    t->poll_n = 0;
    t->last_cpu = KW_CPU_NONE;
    t->switches = 0;
    t->migrations = 0;
    t->run_ticks = 0;
    t->state = KW_THREAD_INACTIVE;
    kw_list_init(&t->node);
    kw_list_init(&t->timeout.node);
    kw_list_init(&t->joinq);
    t->sp = kw_arch_stack_init(t, t->stack_base + words);

    key = kw_lock();
#if !KW_CFG_SMP_AUTO_MIGRATE
    pin(t, place(affinity));
#endif
    kw_list_insert_before(&kw_all_threads, &t->all_node);
    make_ready(t);
    kw_unlock(key);
    return KW_OK;
}

#if !KW_LOCKS_IN_PLACE                   /* else in kw/kw.h / 그 외에는 kw/kw.h에 있다 */
kw_thread_t *kw_thread_self(void)
{
    kw_key_t key = kw_arch_irq_save();
    kw_thread_t *t = kw_current();
    kw_arch_irq_restore(key);
    return t;
}
#endif

uint32_t kw_core_id(void)
{
#if KW_CFG_NUM_CORES == 1
    return 0;
#else
    kw_key_t key = kw_arch_irq_save();
    uint32_t core = kw_arch_core_id();
    kw_arch_irq_restore(key);
    return core;
#endif
}

int kw_thread_preempt_once(kw_thread_t *t)
{
#if KW_CFG_TICK_HZ < 500
    (void)t;
    return KW_ENOTSUP;
#else
    kw_key_t key = kw_lock();
    int rc;
    if (!t || t->state == KW_THREAD_INACTIVE || t->state == KW_ST_DEAD || t->prio == KW_PRIO_IDLE) {
        rc = KW_EINVAL;
    } else if (t->state != KW_ST_READY) {
        rc = t->state == KW_ST_RUNNING && kw_cpu_ptr(t->cpu)->urgent_left ? KW_EBUSY : KW_EAGAIN;
    } else {
        struct kw_cpu *cpu = kw_cpu_ptr(t->rq);
        if (!cpu->online)
            rc = KW_ENODEV;
        else if (cpu->urgent || cpu->urgent_left)
            rc = KW_EBUSY;
        else {
            cpu->urgent = t;
            resched_core(t->rq);
            rc = KW_OK;
        }
    }
    kw_unlock(key);
    return rc;
#endif
}

void kw_thread_yield(void)
{
    kw_key_t key;
    if (kw_arch_in_isr())
        return;
    key = kw_lock();
    kw_current()->yield_req = 1;
    resched_core(kw_arch_core_id());
    kw_unlock(key);
}

int kw_thread_sleep(uint32_t ticks)
{
    kw_key_t key;
    if (kw_arch_in_isr())
        return KW_EISR;
    if (ticks == 0) {
        kw_thread_yield();
        return KW_OK;
    }
    key = kw_lock();
    kw_wait_prepare(NULL, ticks);
    return kw_wait_commit(key) == KW_EISR ? KW_EISR : KW_OK;
}

int kw_thread_sleep_until(kw_tick_t deadline)
{
    kw_key_t key;
    if (kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (deadline <= cur_time()) {
        kw_unlock(key);
        return KW_OK;
    }
    kw_wait_prepare_abs(NULL, 1, deadline);
    return kw_wait_commit(key) == KW_EISR ? KW_EISR : KW_OK;
}

void kw_thread_exit(void)
{
    kw_key_t key = kw_lock();
    kw_thread_t *cur = kw_current();
    if (cur->owned)
        kw_fatal_hook(2, cur);  /* exiting while holding a mutex / mutex를 잡은 채 종료하는 경우 */
    cur->state = KW_ST_DEAD;
    resched_core(kw_arch_core_id());
    kw_unlock(key);
    for (;;)
        kw_arch_cpu_relax();
}

int kw_thread_set_priority(kw_thread_t *t, uint8_t prio)
{
    kw_key_t key;
    if (!t || prio >= KW_CFG_PRIO_LEVELS)
        return KW_EINVAL;
    key = kw_lock();
    t->base_prio = prio;
    kw_prio_update(t);
    kw_unlock(key);
    return KW_OK;
}

/* ---- suspend / resume / join -------------------------------------------
 * 일시 중지, 재개, 종료 대기 */
int kw_thread_suspend(kw_thread_t *t)
{
    kw_key_t key;
    int self = !t;

    if (self && kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (self)
        t = kw_current();
    if (t->state == KW_ST_DEAD || t->state == KW_THREAD_INACTIVE ||
        t->prio == KW_PRIO_IDLE) {
        kw_unlock(key);
        return KW_EINVAL;
    }
    if (self && kw_noblock(key)) {      /* it would run on, suspended by name only
                                         * 일시 중지로 표시만 되고 계속 실행될 수 있다 */
        kw_unlock(key);
        return KW_EISR;
    }
    t->suspend_req = 1;
    if (t->state == KW_ST_READY) {
        ready_remove(t);
        t->state = KW_ST_SUSPENDED;
    } else if (t->state == KW_ST_RUNNING) {
        if (kw_cpu_ptr(t->cpu)->urgent_left)
            t->yield_req = 1;   /* even if resumed before the switch / 전환 전에 재개해도 해제한다 */
        t->state = KW_ST_SUSPENDED;
        resched_core(t->cpu);   /* its core switches it out (IPI if remote)
                                 * 소속 코어에서 다른 스레드로 전환한다. 원격 코어면 IPI를 보낸다. */
    }
    /* BLOCKED: keeps waiting; make_ready() parks it when it is woken.
     * BLOCKED 상태면 계속 기다린다. 깨어날 때 make_ready()가 실행을 보류한다. */
    kw_unlock(key);
    return KW_OK;
}

int kw_thread_resume(kw_thread_t *t)
{
    kw_key_t key;

    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    if (t->suspend_req) {
        t->suspend_req = 0;
        if (t->state == KW_ST_SUSPENDED)
            make_ready(t);
    }
    kw_unlock(key);
    return KW_OK;
}

int kw_thread_join(kw_thread_t *t, uint32_t timeout)
{
    kw_key_t key;

    if (!t)
        return KW_EINVAL;
    if (kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (t == kw_current() || t->state == KW_THREAD_INACTIVE) {
        kw_unlock(key);
        return KW_EINVAL;
    }
    if (t->state == KW_ST_DEAD && t->cpu == KW_CPU_NONE) {
        kw_unlock(key);
        return KW_OK;
    }
    if (timeout == KW_NO_WAIT) {
        kw_unlock(key);
        return KW_EAGAIN;
    }
    kw_wait_prepare(&t->joinq, timeout);
    return kw_wait_commit(key);
}

/* Kernel lock held. Ends any thread but an idle one, also one that is dead and still on its core; for that
 * nothing changes. The caller of kw_thread_abort() does not end itself here: it must not come back.
 * 커널 잠금을 잡은 상태다. 유휴 스레드 이외에는 모두 종료할 수 있다. 이미 종료됐지만 코어에 남은 스레드도 대상이며 이때는
 * 달라지는 것이 없다. kw_thread_abort() 호출자는 반환하면 안 되므로 여기서 자신을 종료하지 않는다. */
static void abort_locked(kw_thread_t *t)
{
    if (t->state == KW_ST_READY)
        ready_remove(t);
    timeout_cancel(&t->timeout);
    t->state = KW_ST_DEAD;
    if (t->waitq)
        leave_queue(t);
    if (t->cpu != KW_CPU_NONE)
        resched_core(t->cpu);       /* its core drops and reaps it / 소속 코어가 실행을 중단하고 정리한다 */
    else
        thread_reap(t);
}

int kw_thread_abort(kw_thread_t *t)
{
    kw_key_t key;
    int r = KW_OK;

    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    if (!kw_noblock(key) && t == kw_current()) {
        kw_unlock(key);
        kw_thread_exit();
    }
    if (t->prio == KW_PRIO_IDLE || t->state == KW_THREAD_INACTIVE)
        r = KW_EINVAL;
    else if (kw_smp_calling(t)) {
        t->abort_req |= KW_ABORT_NO_CALL;       /* kw_smp_call() yields when it is done
                                                 * kw_smp_call()이 끝나면 실행권을 양보한다 */
        t->suspend_req = 0;                     /* and it has to get there / 그 지점까지는 실행해야 한다 */
        if (t->state == KW_ST_SUSPENDED)
            make_ready(t);
        if (t->cpu != KW_CPU_NONE)              /* or it is done just now and has not seen the request
                                                 * 또는 방금 완료해 아직 요청을 보지 못했다 */
            resched_core(t->cpu);
    } else if (t->state != KW_ST_DEAD) {
        abort_locked(t);
    }
    kw_unlock(key);
    return r;
}

#if KW_CFG_MODULES
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags)
{
    kw_key_t key = kw_lock();
    kw_node_t *node = kw_all_threads.next;
    uint32_t n = 0;

    while (node != &kw_all_threads) {
        kw_thread_t *t = KW_CONTAINER(node, kw_thread_t, all_node);

        node = node->next;              /* before the thread may be reaped / 스레드가 정리될 수 있기 전에 처리한다 */
        if (KW_IN_RANGE(t) || KW_IN_RANGE(t->stack_base)) {
            n++;
            if (!(flags & 1u) || t == kw_current())
                continue;
            t->abort_req |= KW_ABORT_NO_MUTEX;
            if (t->cpu != KW_CPU_NONE)  /* it may be taking a mutex right now: its own core decides
                                         * 지금 mutex를 획득하는 중일 수 있으므로 소속 코어에서 결정한다 */
                resched_core(t->cpu);
            else if (!t->mutexes)       /* else at the unlock of the last one / 아니면 마지막 mutex를 풀 때 처리한다 */
                abort_locked(t);
        } else {
            /* A thread of somebody else counts while a blocking call of it is at work on an object of the
             * range: it waits, or it has been woken and has not run since.
             * 다른 소유자의 스레드도 범위 안의 객체에서 대기 가능한 호출을 수행 중이면 센다. 대기 중이거나 깨어난 뒤 아직
             * 실행되지 않은 경우다. */
            const kw_poll_event_t *ev = (const kw_poll_event_t *)t->poll_ev;
            uint32_t i, hit = KW_IN_RANGE(t->waitq) | KW_IN_RANGE(t->wait_counter);

            for (i = 0; i < t->poll_n; i++)
                hit |= KW_IN_RANGE(ev[i].obj);
            n += hit;
        }
    }
    kw_unlock(key);
    return n;
}
#endif

int kw_thread_wakeup(kw_thread_t *t)
{
    kw_key_t key;
    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    if (t->state == KW_ST_BLOCKED && !t->poll_n && !t->notify_wait &&
#if KW_IPI_PACKETS
        (!t->waitq || kw_ipi_sleeping(t)))
#else
        !t->waitq)
#endif
        kw_unblock(t, KW_OK);
    kw_unlock(key);
    return KW_OK;
}

/* ---- direct notifications ----------------------------------------------
 * 직접 알림 */
int kw_thread_notify(kw_thread_t *t, uint32_t bits)
{
    kw_key_t key;
    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    t->notify_bits |= bits;
    if (t->notify_wait && t->state == KW_ST_BLOCKED &&
        (t->notify_bits & t->wait_bits))
        kw_unblock(t, KW_OK);
    kw_unlock(key);
    return KW_OK;
}

int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out)
{
    kw_key_t key;
    kw_thread_t *cur;
    uint32_t got;
    int r = KW_OK;

    if (!mask)
        return KW_EINVAL;
    if (kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    cur = kw_current();
    if (!(cur->notify_bits & mask)) {
        if (timeout == KW_NO_WAIT) {
            kw_unlock(key);
            return KW_EAGAIN;
        }
        cur->wait_bits = mask;
        cur->notify_wait = 1;
        kw_wait_prepare(NULL, timeout);
        r = kw_wait_commit(key);
        key = kw_lock();
        cur->notify_wait = 0;
    }
    got = cur->notify_bits & mask;
    cur->notify_bits &= ~got;
    kw_unlock(key);
    if (out)
        *out = got;
    return got ? KW_OK : r;
}

void kw_thread_set_data(kw_thread_t *t, void *data) { t->user_data = data; }
void *kw_thread_get_data(const kw_thread_t *t) { return t->user_data; }

/* ---- core migration ----------------------------------------------------
 * 코어 이동 */
int kw_thread_set_affinity(kw_thread_t *t, uint32_t affinity)
{
    kw_key_t key;
    int self = !t;

    affinity &= KW_CORE_MASK_ALL;
    if (!affinity)
        return KW_EINVAL;
    if (self && kw_arch_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (self)
        t = kw_current();
    if (t->prio == KW_PRIO_IDLE) {
        kw_unlock(key);
        return KW_EINVAL;
    }
#if KW_CFG_SMP_AUTO_MIGRATE
    uint32_t effective = affinity;
#else
    uint8_t home = place(affinity);
    uint32_t effective = KW_CORE(home);
#endif
    if (self && !(effective & KW_CORE(kw_arch_core_id())) && kw_noblock(key)) {
        kw_unlock(key);         /* it would have to leave this core before the call returns
                                 * 호출이 반환하기 전에 이 코어를 떠나야 한다 */
        return KW_EISR;
    }
    if (t->state == KW_ST_READY)
        ready_remove(t);
    t->affinity = affinity;
#if !KW_CFG_SMP_AUTO_MIGRATE
    pin(t, home);
#endif
    if (t->state == KW_ST_READY)
        enqueue_ready(t, 0);
    else if (t->cpu != KW_CPU_NONE && !(effective & KW_CORE(t->cpu)))
        resched_core(t->cpu);   /* evict it from the core it is on / 현재 코어에서 내보낸다 */
    kw_unlock(key);             /* a self-migration switches cores here / 스스로 이동할 때 여기서 코어가 바뀐다 */
    return KW_OK;
}

uint32_t kw_thread_get_affinity(const kw_thread_t *t)
{
#if KW_CFG_SMP_AUTO_MIGRATE
    return t ? t->affinity : 0;
#else
    return t && t->affinity ? KW_CORE(t->rq) : 0;
#endif
}

int kw_thread_migrate(kw_thread_t *t, uint32_t core)
{
    if (core >= KW_CFG_NUM_CORES)
        return KW_EINVAL;
    return kw_thread_set_affinity(t, 1u << core);
}

/* ---- introspection -----------------------------------------------------
 * 내부 상태 조회 */
void kw_copy_name(char *to, const char *name)
{
    uint32_t i = 0;

    for (; name && name[i] && i < KW_THREAD_NAME_LEN - 1u; i++)
        to[i] = name[i];
    to[i] = 0;
}

/* enum kw_thread_state. Kernel lock held.
 * enum kw_thread_state 값이다. 커널 잠금을 잡은 상태다. */
static uint8_t state_of(const kw_thread_t *t)
{
    return t->state == KW_ST_BLOCKED && !t->waitq && !t->poll_n && !t->notify_wait ? KW_THREAD_SLEEPING : t->state;
}

static void fill_info(const kw_thread_t *t, kw_thread_info_t *info)
{
    uint64_t cycles = t->run_cycles;

    info->thread = t;
    kw_copy_name(info->name, t->name);
    info->state = state_of(t);
    info->prio = t->prio;
    info->base_prio = t->base_prio;
    info->cpu = t->cpu != KW_CPU_NONE ? t->cpu : t->last_cpu;
    info->suspend_pending = t->suspend_req && t->state != KW_ST_SUSPENDED;
    info->affinity = kw_thread_get_affinity(t);
    info->stack_size = t->stack_size;
    info->stack_unused = 0;
    info->switches = t->switches;
    info->migrations = t->migrations;
    info->run_ticks = t->run_ticks;
#if KW_LOCAL_RR
    if (t->cpu != KW_CPU_NONE && kw_cpu_current(kw_cpu_ptr(t->cpu)) == t)
        cycles += kw_atomic_get_relaxed(&kw_cpu_ptr(t->cpu)->local_cycles);
#endif
    info->run_us = kw_arch_cycles_to_us(cycles);
}

int kw_thread_state(const kw_thread_t *t)
{
    kw_key_t key;
    int state;

    if (!t)
        return KW_THREAD_INACTIVE;
    key = kw_lock();
    state = state_of(t);
    kw_unlock(key);
    return state;
}

int kw_thread_get_info(const kw_thread_t *t, kw_thread_info_t *info)
{
    kw_key_t key;
    if (!t || !info)
        return KW_EINVAL;
    key = kw_lock();
    fill_info(t, info);
    kw_unlock(key);
    if (t->stack_base)          /* scanned outside the lock: can be long / 오래 걸릴 수 있어 잠금을 풀고 검색한다 */
        info->stack_unused = kw_thread_stack_unused(t);
    return KW_OK;
}

/* Index of the first used word of t's stack at or behind word i (word 0 is the overflow mark), looking at
 * `most` words at most.
 * t의 스택에서 워드 i부터 최대 `most`개를 살펴 처음 사용된 워드의 인덱스를 구한다. 워드 0은 오버플로 표식이다. */
static inline __attribute__((always_inline)) uint32_t stack_scan(const kw_thread_t *t, uint32_t i, uint32_t most)
{
    uint32_t words = t->stack_size / (uint32_t)sizeof(uint32_t);

    while (most-- && i < words && t->stack_base[i] == KW_STACK_FILL)
        i++;
    return i;
}

uint32_t kw_thread_stack_unused(const kw_thread_t *t)
{
    return (stack_scan(t, 1, ~0u) - 1u) * (uint32_t)sizeof(uint32_t);
}

#define STACK_SCAN_WORDS 32u            /* per hold of the kernel lock: about 500 cycles on a Cortex-M0
                                         * 커널 잠금을 한 번 잡을 때마다 Cortex-M0에서 약 500사이클 */

/* Fills in stack_unused of a snapshot. The scan of a stack can be long, so it goes in slices. The thread is found again in
 * the list under each hold: one that has ended meanwhile is not touched, its number stays at what was counted so far.
 * 스냅샷의 stack_unused를 채운다. 스택 검사가 오래 걸릴 수 있으므로 나눠서 진행한다. 잠금을 잡을 때마다 목록에서 스레드를 다시
 * 찾는다. 그사이에 종료된 스레드는 건드리지 않고 지금까지 센 값만 남긴다. */
static inline __attribute__((always_inline)) void stack_count(kw_thread_info_t *info)
{
    kw_key_t key;
    kw_node_t *node;
    uint32_t w = 1, stop;

    do {
        stop = 0;
        key = kw_lock();
        for (node = kw_all_threads.next; node != &kw_all_threads; node = node->next)
            if (KW_CONTAINER(node, kw_thread_t, all_node) == info->thread) {
                stop = w + STACK_SCAN_WORDS;
                w = stack_scan(info->thread, w, STACK_SCAN_WORDS);
                break;
            }
        kw_unlock(key);
    } while (w == stop);                /* the slice was used up: go on / 이번 분량을 다 썼으므로 이어서 검사한다 */
    info->stack_unused = (w - 1u) * (uint32_t)sizeof(uint32_t);
}

int kw_thread_info_nth(uint32_t n, kw_thread_info_t *info)
{
    kw_key_t key;
    kw_node_t *node;

    if (!info)
        return KW_EINVAL;
    key = kw_lock();
    for (node = kw_all_threads.next; node != &kw_all_threads && n != 0u; node = node->next)
        n--;
    if (node == &kw_all_threads) {
        kw_unlock(key);
        return KW_ENOENT;
    }
    fill_info(KW_CONTAINER(node, kw_thread_t, all_node), info);
    kw_unlock(key);
    stack_count(info);
    return KW_OK;
}

uint32_t kw_thread_list(kw_thread_info_t *buf, uint32_t max)
{
    kw_key_t key = kw_lock();
    uint32_t n = 0, i;
    kw_node_t *node;

    for (node = kw_all_threads.next; node != &kw_all_threads && n < max;
         node = node->next)
        fill_info(KW_CONTAINER(node, kw_thread_t, all_node), &buf[n++]);
    kw_unlock(key);
    for (i = 0; i < n; i++)
        stack_count(&buf[i]);
    return n;
}

uint32_t kw_cores_online(void)
{
    kw_key_t key = kw_lock();
    uint32_t mask = 0, i;
    for (i = 0; i < KW_CFG_NUM_CORES; i++)
        if (kw_cpus[i].online)
            mask |= 1u << i;
    kw_unlock(key);
    return mask;
}

int kw_core_get_info(uint32_t core, kw_core_info_t *info)
{
    kw_key_t key;
    struct kw_cpu *cpu;

    if (core >= KW_CFG_NUM_CORES || !info)
        return KW_EINVAL;
    key = kw_lock();
    cpu = kw_cpu_ptr(core);
    info->online = cpu->online;
    info->current = kw_cpu_current(cpu) == &cpu->idle ? NULL : kw_cpu_current(cpu);
    kw_copy_name(info->current_name, kw_cpu_current(cpu)->name);
    info->switches = cpu->switches;
    info->ready = cpu->nr_ready;
    {
        kw_tick_t now = cur_time();
        info->idle_ticks = now > cpu->busy_ticks ? now - cpu->busy_ticks : 0;
    }
    kw_unlock(key);
    return KW_OK;
}

/* ---- software timers ---------------------------------------------------
 * 소프트웨어 타이머 */
void kw_timer_init(kw_timer_t *t, void (*cb)(void *), void *arg)
{
    t->cb = cb;
    t->arg = arg;
    t->period = 0;
    t->status = 0;
    kw_list_init(&t->waitq);
    t->to.active = 0;
    t->to.kind = KW_TO_TIMER;
    kw_list_init(&t->to.node);
}

int kw_timer_start(kw_timer_t *t, uint32_t delay, uint32_t period)
{
    kw_key_t key;
    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    timeout_cancel(&t->to);
    t->status = 0;
    t->period = period;
    timeout_add(&t->to, cur_time() + (delay ? delay : 1u));
    kw_unlock(key);
    return KW_OK;
}

int kw_timer_stop_locked(kw_timer_t *t)
{
    int ran = t->to.active;

    timeout_cancel(&t->to);
    t->period = 0;
    timer_wake(t);
    return ran;
}

int kw_timer_stop(kw_timer_t *t)
{
    kw_key_t key;
    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    (void)kw_timer_stop_locked(t);
    kw_unlock(key);
    return KW_OK;
}

#if KW_CFG_MODULES
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi)
{
    uint32_t n = 0, busy = 0;
    kw_timer_t *found;

    do {
        kw_key_t key = kw_lock();
        kw_node_t *node;

        found = NULL;
        for (node = timeouts.next; node != &timeouts && !found; node = node->next) {
            kw_timer_t *tm = KW_CONTAINER(KW_CONTAINER(node, struct kw_timeout, node), kw_timer_t, to);
            if (tm->to.kind != KW_TO_THREAD && (KW_IN_RANGE(tm) || KW_IN_RANGE(tm->cb)))
                found = tm;
        }
        if (found) {                    /* before the unlock: behind it the owner may stop it and use its memory again
                                         * 잠금을 풀기 전에 처리한다. 풀고 나면 소유자가 타이머를 멈추고 메모리를 재사용할 수
                                         * 있다. */
            (void)kw_timer_stop_locked(found);
            n++;
        }
#if KW_CFG_NUM_CORES > 1
        /* Callbacks are interrupt code and short, so whose they are is not recorded: wait until none runs on
         * another core. One of the range may have started its timer again, so look once more. On one core a
         * thread that runs proves that no callback does.
         * 콜백은 짧은 인터럽트 코드이므로 어느 타이머의 콜백인지 기록하지 않는다. 다른 코어에서 실행 중인 콜백이 없어질 때까지
         * 기다린다. 범위 안의 콜백이 자기 타이머를 다시 시작했을 수 있어 한 번 더 확인한다. 단일 코어에서는 스레드가 실행
         * 중이면 콜백이 실행 중일 수 없다. */
        busy = running_cbs;
#endif
        kw_unlock(key);
    } while (found || busy);
    return n;
}
#endif

uint32_t kw_timer_status_get(kw_timer_t *t)
{
    kw_key_t key = kw_lock();
    uint32_t s = t->status;
    t->status = 0;
    kw_unlock(key);
    return s;
}

uint32_t kw_timer_status_sync(kw_timer_t *t)
{
    kw_key_t key = kw_lock();
    uint32_t s;
    if (!t->status && t->to.active && !kw_noblock(key)) {
        kw_thread_t *cur = kw_current();
        kw_wait_prepare(&t->waitq, KW_FOREVER);
        (void)kw_wait_commit(key);
        return (uint32_t)(uintptr_t)cur->wait_data;     /* from timer_wake(): the timer may be gone
                                                         * timer_wake()가 전달한 값이다. 타이머는 이미 사라졌을 수 있다. */
    }
    s = t->status;
    t->status = 0;
    kw_unlock(key);
    return s;
}

/* ---- exports for loadable modules ------------------------------------------------------------------
 * 동적 모듈용 내보내기 항목 */
#include <kw/kw_export.h>
KW_EXPORT_HEADER(kernel, "kw/kw.h");
KW_EXPORT_HEADER(kernel, "kw/kw_atomic.h");
KW_EXPORT_RULE(kernel, "nofollow kw_thread kw_mutex kw_node");     /* bookkeeping inside public objects
     * 공개 객체 안의 관리 정보 */
KW_EXPORT_RULE(kernel, "const KW_CFG_TICK_HZ KW_CFG_PRIO_LEVELS"); /* in modules through KW_MS() and KW_PRIO_LOWEST
     * 모듈은 KW_MS()와 KW_PRIO_LOWEST를 통해 사용한다 */
KW_EXPORT_RULE(kernel, "const KW_NO_WAIT KW_FOREVER KW_AFFINITY_ANY KW_EVT_ANY KW_EVT_ALL KW_EVT_CLEAR");
KW_EXPORT_RULE(kernel, "const KW_ETIMEOUT KW_EAGAIN KW_EINVAL KW_EISR KW_EPERM KW_ENOMEM KW_EBUSY KW_EEXIST");
KW_EXPORT_RULE(kernel, "const KW_THREAD_INACTIVE KW_THREAD_READY KW_THREAD_RUNNING KW_THREAD_BLOCKED KW_THREAD_SUSPENDED "
                       "KW_THREAD_DEAD KW_THREAD_SLEEPING");
KW_EXPORT(kernel, kw_tick_get);
KW_EXPORT(kernel, kw_uptime_ms);
#if !KW_LOCKS_IN_PLACE
KW_EXPORT(kernel, kw_irq_lock);
KW_EXPORT(kernel, kw_irq_unlock);
KW_EXPORT(kernel, kw_is_in_isr);
KW_EXPORT(kernel, kw_spin_lock);
KW_EXPORT(kernel, kw_spin_unlock);
KW_EXPORT(kernel, kw_thread_self);
#elif KW_CFG_MODULES                    /* the real functions, from the bodies in kw/kw.h / kw/kw.h의 본문에서 만든 실제 함수 */
KW_EXPORT_THIN(kernel, kw_irq_lock);
KW_EXPORT_THIN(kernel, kw_irq_unlock);
KW_EXPORT_THIN(kernel, kw_is_in_isr);
KW_EXPORT_THIN(kernel, kw_spin_lock);
KW_EXPORT_THIN(kernel, kw_spin_unlock);
KW_EXPORT_THIN(kernel, kw_thread_self);
#endif
KW_EXPORT(kernel, kw_thread_create);
KW_EXPORT(kernel, kw_thread_yield);
KW_EXPORT(kernel, kw_thread_sleep);
KW_EXPORT(kernel, kw_thread_join);
KW_EXPORT(kernel, kw_thread_exit);
KW_EXPORT(kernel, kw_thread_notify);
KW_EXPORT(kernel, kw_thread_notify_wait);
KW_EXPORT(kernel, kw_timer_init);
KW_EXPORT(kernel, kw_timer_start);
KW_EXPORT(kernel, kw_timer_stop);
KW_EXPORT(kernel, kw_timer_status_get);
KW_EXPORT(kernel, kw_timer_status_sync);
