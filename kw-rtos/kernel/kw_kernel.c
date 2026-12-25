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
 */
#include "kw_internal.h"
#include <kw/linker.h>
#if KW_CFG_CRASH_RECORD
#include <kw/crash.h>
#endif
#if KW_CFG_LOG_LEVEL > 0
#include <kw/log.h>                 /* kw_log_kick(), kw_log_thread_gone(); this file writes no messages */
#endif

/* An image without a source of the tick would build and start, and every sleep and time-out would wait for ever. */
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
 * without the lock using the sequence counter. */
static volatile kw_tick_t kw_now;
static uint32_t now_seq;
#if KW_CFG_TICKLESS
static uint32_t expire_hint;    /* low 32 bits of the earliest deadline */
#endif

static void set_now(kw_tick_t v)
{
    KW_ASSERT_KLOCK();
    kw_arch_store(&now_seq, now_seq + 1u);      /* odd: changing */
    kw_smp_mb();
    kw_now = v;
    kw_smp_mb();
    kw_arch_store(&now_seq, now_seq + 1u);
}

/* Current time, kernel lock held. With a shared clock (tickless) time moves
 * on by itself; kw_now only follows when timeouts are processed. */
static kw_tick_t cur_time(void)
{
#if KW_CFG_TICKLESS
    kw_tick_t t = kw_arch_clock_ticks();
    return t > kw_now ? t : kw_now;
#else
    return kw_now;
#endif
}

/* Charge the CPU time since the last call on this core to `t`. */
static void account(struct kw_cpu *cpu, kw_thread_t *t)
{
    uint32_t now = kw_arch_cycles_local();
    t->run_cycles += (uint32_t)(now - cpu->stamp);
    cpu->stamp = now;
}

__attribute__((weak)) void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)code;
    (void)thread;
    (void)kw_arch_irq_save();
#if KW_CFG_CRASH_RECORD
    if (code != 4)                      /* a CPU fault: kw_fault_handle() has recorded it */
        kw_crash_capture(KW_CRASH_FATAL, (uint32_t)code, thread, NULL, (uint32_t)(uintptr_t)__builtin_return_address(0), 0u);
#endif
    for (;;)
        kw_arch_cpu_relax();
}

/* ---- kernel lock and object locks -------------------------------------- */
#if KW_CFG_NUM_CORES > 1 && KW_CFG_KLOCK_FAIR
/* First come, first served: a core draws a ticket and waits for its number. */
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
    kw_arch_store(&klock_serving, klock_serving + 1u);  /* only the holder writes it */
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
        kw_fatal_hook(2, NULL);         /* this core holds it: it would wait for itself */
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

/* The lock, not the interrupt mask. */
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
    kw_raw_unlock(l);           /* last: whoever gets the lock next may destroy the object */
}

/* ---- per-core run queues ----------------------------------------------- */
/* Every core has its own run queue. A ready thread sits in exactly one of
 * them (thread->rq). Two rules keep the global guarantee "no ready thread
 * waits while a core it may use runs something less urgent or idles":
 *   push: whenever a thread becomes ready, and whenever a core reschedules,
 *         waiting threads are moved to a core that can run them right now;
 *   pull: whenever a core picks what to run, it takes a more urgent thread
 *         from another core's queue if there is one.
 * A thread prefers the core it last ran on, so it normally stays put. */
static void rq_add(uint32_t core, kw_thread_t *t, int at_head)
{
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    kw_list_t *q = &cpu->ready_q[t->prio];

    kw_list_insert_before(at_head ? q->next : q, &t->node);
    cpu->ready_map |= 1u << t->prio;
    cpu->nr_ready++;
    t->rq = (uint8_t)core;
}

static void ready_remove(kw_thread_t *t)
{
    struct kw_cpu *cpu = kw_cpu_ptr(t->rq);

    kw_list_remove(&t->node);
    if (kw_list_empty(&cpu->ready_q[t->prio]))
        cpu->ready_map &= ~(1u << t->prio);
    cpu->nr_ready--;
}

/* Most urgent thread in a core's own queue, or NULL. */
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
 * while the caller relies on the switch at its unmask (kw_wait_commit()). */
static __attribute__((noinline)) void resched_core(uint32_t core)      /* many callers: smaller out of line */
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

/* Would this core switch to a thread of priority `prio` right away? Cores
 * with a reschedule already pending are left alone: they are about to pick
 * for themselves. */
static int core_can_take(const struct kw_cpu *cpu, uint32_t prio)
{
    return cpu->online && !cpu->resched && !kw_cpu_current(cpu)->sched_lock &&
           kw_cpu_current(cpu)->prio > prio;
}

/* A core that can run `t` now: the one it last ran on if possible, else an
 * idle one, else the one running the least urgent thread. -1 if none.
 * `exclude` is a core not to consider (KW_CPU_NONE for no exclusion). */
static int find_target(const kw_thread_t *t, uint32_t exclude)
{
#if KW_CFG_NUM_CORES == 1
    return (exclude != 0u && core_can_take(kw_cpu_ptr(0), t->prio)) ? 0 : -1;
#else
    uint32_t self = kw_arch_core_id();
    uint32_t best_prio = t->prio, c;
    int best = -1;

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
 * away rather than after this core has rescheduled. */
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

/* Put a ready thread on a run queue. */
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
     * else on the allowed core with the shortest queue. */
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

#if KW_CFG_NUM_CORES == 1               /* no other queue to pull from, no other core to push to */
#define steal(core, limit, equal_ok) ((kw_thread_t *)NULL)
#define push_waiting(core)           ((void)0)
#else
/* Pull: the most urgent thread in another core's queue that `core` may run
 * and whose priority beats `limit` (or equals it, if equal_ok). */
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
                if (!(t->affinity & (1u << core)))
                    continue;
                /* Its own core was already told to run it: leave it. */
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
 * that gets free looks in all queues itself, steal(). */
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
 * some other core's queue? Used to share time across cores fairly. */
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

static void make_ready(kw_thread_t *t)
{
    if (t->suspend_req) {
        /* Park it. If it is still live on a CPU, that CPU switches it out. */
        t->state = KW_ST_SUSPENDED;
        return;
    }
    if (t->cpu != KW_CPU_NONE) {
        /* Still live on a CPU (its switch-out has not happened yet). */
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
        resched_core(t->cpu);   /* lowered: someone else may deserve the CPU */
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

/* ---- timeouts ---------------------------------------------------------- */
/* The earliest deadline changed: tell the tick fast path and the alarm. */
static void alarm_update(void)
{
#if KW_CFG_TICKLESS
    kw_tick_t d = KW_TICK_NEVER, soon = cur_time() + 0x7FFFFFFFu;
    uint32_t hint = (uint32_t)soon;     /* nothing before: a later deadline would look like the past in 32 bits */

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

/* ---- blocking ---------------------------------------------------------- */
kw_tick_t kw_now_locked(void) { return cur_time(); }

void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t deadline)
{
    kw_thread_t *cur = kw_current();

    if (cur->state == KW_ST_DEAD) {     /* kw_thread_abort() on another core got in first */
        kw_arch_pend_switch();          /* leave at the unlock, whether or not its IPI is here */
        return;
    }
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

/* No switch can happen. KW_EISR also for a thread that was ended meanwhile: it goes when it unmasks, and got nothing. */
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
    kw_unlock(key);             /* the context switch happens here */
    return cur->wait_result;
}

int kw_wait_block(kw_key_t *key, kw_spinlock_t *l, uint32_t *nwait)
{
    kw_thread_t *cur = kw_current();
    int r;

    /* Set until this thread is back under the kernel lock: an abort takes it out of nwait
     * (thread_reap()), and kw_thread_scan_range() sees that it will come back to the object. */
    cur->wait_counter = nwait;
    if (l)
        kw_raw_unlock(l);
    r = kw_wait_commit(*key);
    *key = kw_lock();
    cur->wait_counter = NULL;   /* the caller lowers *nwait itself, in this hold */
    return r;
}

int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait)
{
    int r = kw_wait_block(&key, l, nwait);

    kw_nwait_dec(nwait);        /* the last access to the object */
    kw_unlock(key);
    return r;
}

/* Take a thread off the queue on which it waits (t->waitq) without what it waits for. Whoever it held back or urged on
 * learns it here and not when the thread runs next: that can be long after, or never. */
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
 * it may still be on its way into a wait. */
static void thread_reap(kw_thread_t *t)
{
    kw_poll_cancel(t);
    if (t->wait_counter) {
        kw_nwait_dec(t->wait_counter);
        t->wait_counter = NULL;
    }
    kw_list_remove(&t->all_node);
#if KW_CFG_LOG_LEVEL > 0
    kw_log_thread_gone(t);              /* before a joiner uses the object for something else */
#endif
    while (!kw_list_empty(&t->joinq))
        kw_unblock(kw_waitq_first(&t->joinq), KW_OK);
}

#define ABORT_LATER (KW_CFG_MODULES || KW_CFG_NUM_CORES > 1)
#if ABORT_LATER
static void abort_locked(kw_thread_t *t);

/* `cur`, the thread that runs on this core, is dead or is to go. Its context is saved, so it is not inside a mutex call and
 * its count is right. With a mutex in its hands or a cross-core call under way it stays until kw_mutex_unlock() or the end
 * of the call. */
KW_SLOW void end_if_due(kw_thread_t *cur)
{
    if (kw_smp_calling(cur)) {
        if (cur->state == KW_ST_DEAD) {     /* an abort from another core met it on its way into the call: take it back */
            cur->state = KW_ST_RUNNING;
            cur->abort_req |= KW_ABORT_NO_CALL;
        }
    } else if (cur->abort_req && (!cur->mutexes || (cur->abort_req & KW_ABORT_NO_CALL))) {
        abort_locked(cur);
    }
}
#endif

/* ---- context switch ---------------------------------------------------- */
/* Called by the port with the outgoing context fully saved at `sp`.
 * Returns the context to resume on this core. */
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
    cpu->resched = 0;
    account(cpu, cur);
    if (cur->stack_base && cur->stack_base[0] != KW_STACK_MAGIC)
        kw_fatal_hook(1, cur);
#if ABORT_LATER
    if (cur->state == KW_ST_DEAD || cur->abort_req)
        end_if_due(cur);
#endif

    /* May the current thread keep this core? Not if it stopped running or
     * was migrated away from this core. */
    cur_ok = cur->state == KW_ST_RUNNING &&
             (cur == idle || (cur->affinity & (1u << core)));
    if (cur_ok && cur != idle && cur->sched_lock) {
        next = cur;                     /* preemption is locked out */
    } else {
        kw_thread_t *own = rq_best(cpu), *pulled;

        /* First choose between the current thread and this core's queue. */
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
         * whose time slice ended also gives way to an equal waiting there. */
        pulled = steal(core, next->prio,
                       next == cur && cur != idle && cur->yield_req);
        if (pulled)
            next = pulled;
    }

    if (next != cur) {
        int requeue = (cur != idle && cur->state == KW_ST_RUNNING);
        int at_head = 1;                /* preempted: keeps its turn */

        if (requeue && cur->yield_req) { /* slice used up or yielded */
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
        if (next->last_cpu != core) {
            if (next->last_cpu != KW_CPU_NONE)
                next->migrations++;
            next->last_cpu = (uint8_t)core;
        }
        kw_cpu_current(cpu) = next;
        cpu->switches++;
#ifdef KW_ARCH_SWITCH_HOOK
        KW_ARCH_SWITCH_HOOK(next);      /* e.g. move the MPU stack guard */
#endif
        if (requeue) {
            /* Queued only now that this core shows what it runs next, so
             * the displaced thread can go straight to a core that is free. */
            cur->state = KW_ST_READY;
            enqueue_ready(cur, at_head);
        }
        if (cur->state == KW_ST_DEAD)
            thread_reap(cur);   /* its context is no longer in use */
    }
    cur->yield_req = 0;
    push_waiting(core);
    ret = next->sp;
    kw_unlock(key);
    return ret;
}

/* ---- tick -------------------------------------------------------------- */
#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
static uint32_t running_cbs;    /* timer callbacks that are executing now, on any core (kernel lock) */
#endif

/* Kernel lock held. A waiter of kw_timer_status_sync() gets the count here and does not come back to the
 * timer, which may be gone when the waiter runs. The first one takes the count, the others get 0. */
static void timer_wake(kw_timer_t *tm)
{
    while (!kw_list_empty(&tm->waitq)) {
        kw_thread_t *w = kw_waitq_first(&tm->waitq);
        w->wait_data = (void *)(uintptr_t)tm->status;
        tm->status = 0;
        kw_unblock(w, KW_OK);
    }
}

/* Move time forward by n ticks, expiring timeouts in deadline order. */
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
                cb(arg);                /* callbacks run without the lock */
                key = kw_lock();
#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
                running_cbs--;
#endif
            }
        }
    }
    if (target > kw_now)                /* a callback may have let others go further */
        set_now(target);
    alarm_update();
    return key;
}

#if KW_CFG_TICKLESS
/* Process every timeout that is due according to the shared clock. */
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
    kw_arch_clock_skip(n);      /* time is the clock's: move the clock */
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
    const uint32_t most = 500000u;      /* the port multiplies by the clock in MHz: that fits 32 bits up to 8 GHz */

    for (; usec > most; usec -= most)
        kw_arch_busy_wait(most);
    kw_arch_busy_wait(usec);
}

/* ---- interrupts, spinlocks, scheduler lock ----------------------------- */
#if !KW_LOCKS_IN_PLACE                   /* else in kw/kw.h */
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
        resched_core(kw_arch_core_id());    /* take any deferred preemption */
    kw_unlock(key);
}

/* A counter of ticks that only this core writes. Others read it under the kernel lock, in two halves: so the step that
 * changes both takes it. */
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

/* Periodic tick, on every core that is running a thread. Written to stay
 * off the kernel lock: per-core counters are touched only by this core
 * (the scheduler cannot run on it while this handler does), and the lock is
 * taken only when a timeout is due or a time slice has ended. */
void kw_tick_isr(void)
{
    uint32_t core = kw_arch_core_id();
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    kw_thread_t *cur;
    kw_key_t key;

#if KW_CFG_TICKLESS
    if ((int32_t)((uint32_t)kw_arch_clock_ticks() -
                  kw_atomic_get_relaxed(&expire_hint)) >= 0) {
        key = kw_lock();
        key = expire_locked(key);
        kw_unlock(key);
    }
#else
    if (core == KW_CFG_TICK_CORE) {
        key = kw_lock();
        key = advance_locked(key, 1);
        kw_unlock(key);
    }
#endif

#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();                      /* on every core: one that never idles hands its records over here */
#endif
    cur = kw_cpu_current(cpu);
    count_tick(&cur->run_ticks);
    if (cur == &cpu->idle)
        return;
    count_tick(&cpu->busy_ticks);
#if KW_CFG_TIME_SLICE_TICKS > 0
    if (cur->slice_left)
        cur->slice_left--;
    if (cur->slice_left == 0) {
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

/* Lock-free: safe from any context, on any core. */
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

/* ---- kernel start ------------------------------------------------------ */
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
        idle->run_cycles = 0;
        idle->wait_counter = NULL;
        idle->notify_wait = 0;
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
        idle->last_cpu = (uint8_t)i;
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
     * tells boot context from threads, and no thread runs while core 0 is still in main(). */
    if (kw_arch_core_id() != 0u)
        while (!*(volatile uint8_t *)&kw_cpus[0].online)
            kw_arch_cpu_relax();
#endif
#if defined(kw_soc_clock_start) && (KW_CFG_TICKLESS || KW_CFG_TICK_FROM_SYSTIMER)
    /* No core schedules yet, so nobody reads the clock while it starts. */
    if (kw_arch_core_id() == 0u)
        kw_soc_clock_start();
#endif
    /* Interrupts stay masked until the port has set up the idle context. */
    (void)kw_lock();
    cpu = kw_cpu_ptr(kw_arch_core_id());
    kw_cpu_current(cpu) = &cpu->idle;
    cpu->online = 1;
    cpu->resched = 1;
    kw_arch_pend_switch();      /* pick up ready threads right after start */
    klock_drop();               /* interrupts stay masked */
    kw_arch_start(&cpu->idle);  /* never returns */
}

KW_USED void kw_idle_loop(void)
{
    for (;;) {
#if KW_CFG_LOG_LEVEL > 0 && !KW_CFG_TICKLESS
        kw_log_kick();                  /* tickless: kw_arch_idle() does it, with interrupts masked before it sleeps */
#endif
        kw_arch_idle();
    }
}

/* ---- threads ----------------------------------------------------------- */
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
    kw_list_insert_before(&kw_all_threads, &t->all_node);
    make_ready(t);
    kw_unlock(key);
    return KW_OK;
}

#if !KW_LOCKS_IN_PLACE                   /* else in kw/kw.h */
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
        kw_fatal_hook(2, cur);  /* exiting while holding a mutex */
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

/* ---- suspend / resume / join ------------------------------------------- */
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
    if (self && kw_noblock(key)) {      /* it would run on, suspended by name only */
        kw_unlock(key);
        return KW_EISR;
    }
    t->suspend_req = 1;
    if (t->state == KW_ST_READY) {
        ready_remove(t);
        t->state = KW_ST_SUSPENDED;
    } else if (t->state == KW_ST_RUNNING) {
        t->state = KW_ST_SUSPENDED;
        resched_core(t->cpu);   /* its core switches it out (IPI if remote) */
    }
    /* BLOCKED: keeps waiting; make_ready() parks it when it is woken. */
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
 * nothing changes. The caller of kw_thread_abort() does not end itself here: it must not come back. */
static void abort_locked(kw_thread_t *t)
{
    if (t->state == KW_ST_READY)
        ready_remove(t);
    timeout_cancel(&t->timeout);
    t->state = KW_ST_DEAD;
    if (t->waitq)
        leave_queue(t);
    if (t->cpu != KW_CPU_NONE)
        resched_core(t->cpu);       /* its core drops and reaps it */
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
        t->abort_req |= KW_ABORT_NO_CALL;       /* kw_smp_call() yields when it is done */
        t->suspend_req = 0;                     /* and it has to get there */
        if (t->state == KW_ST_SUSPENDED)
            make_ready(t);
        if (t->cpu != KW_CPU_NONE)              /* or it is done just now and has not seen the request */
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

        node = node->next;              /* before the thread may be reaped */
        if (KW_IN_RANGE(t) || KW_IN_RANGE(t->stack_base)) {
            n++;
            if (!(flags & 1u) || t == kw_current())
                continue;
            t->abort_req |= KW_ABORT_NO_MUTEX;
            if (t->cpu != KW_CPU_NONE)  /* it may be taking a mutex right now: its own core decides */
                resched_core(t->cpu);
            else if (!t->mutexes)       /* else at the unlock of the last one */
                abort_locked(t);
        } else {
            /* A thread of somebody else counts while a blocking call of it is at work on an object of the
             * range: it waits, or it has been woken and has not run since. */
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
    if (t->state == KW_ST_BLOCKED && !t->waitq && !t->poll_n && !t->notify_wait)
        kw_unblock(t, KW_OK);
    kw_unlock(key);
    return KW_OK;
}

/* ---- direct notifications ---------------------------------------------- */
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

/* ---- core migration ---------------------------------------------------- */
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
    if (self && !(affinity & (1u << kw_arch_core_id())) && kw_noblock(key)) {
        kw_unlock(key);         /* it would have to leave this core before the call returns */
        return KW_EISR;
    }
    t->affinity = affinity;
    if (t->state == KW_ST_READY) {
        ready_remove(t);        /* choose its run queue again */
        enqueue_ready(t, 0);
    }
    else if (t->cpu != KW_CPU_NONE && !(affinity & (1u << t->cpu)))
        resched_core(t->cpu);   /* evict it from the core it is on */
    kw_unlock(key);             /* a self-migration switches cores here */
    return KW_OK;
}

uint32_t kw_thread_get_affinity(const kw_thread_t *t)
{
    return t ? t->affinity : 0;
}

int kw_thread_migrate(kw_thread_t *t, uint32_t core)
{
    if (core >= KW_CFG_NUM_CORES)
        return KW_EINVAL;
    return kw_thread_set_affinity(t, 1u << core);
}

/* ---- introspection ----------------------------------------------------- */
void kw_copy_name(char *to, const char *name)
{
    uint32_t i = 0;

    for (; name && name[i] && i < KW_THREAD_NAME_LEN - 1u; i++)
        to[i] = name[i];
    to[i] = 0;
}

/* enum kw_thread_state. Kernel lock held. */
static uint8_t state_of(const kw_thread_t *t)
{
    return t->state == KW_ST_BLOCKED && !t->waitq && !t->poll_n && !t->notify_wait ? KW_THREAD_SLEEPING : t->state;
}

static void fill_info(const kw_thread_t *t, kw_thread_info_t *info)
{
    info->thread = t;
    kw_copy_name(info->name, t->name);
    info->state = state_of(t);
    info->prio = t->prio;
    info->base_prio = t->base_prio;
    info->cpu = t->cpu != KW_CPU_NONE ? t->cpu : t->last_cpu;
    info->suspend_pending = t->suspend_req && t->state != KW_ST_SUSPENDED;
    info->affinity = t->affinity;
    info->stack_size = t->stack_size;
    info->stack_unused = 0;
    info->switches = t->switches;
    info->migrations = t->migrations;
    info->run_ticks = t->run_ticks;
    info->run_us = kw_arch_cycles_to_us(t->run_cycles);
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
    if (t->stack_base)          /* scanned outside the lock: can be long */
        info->stack_unused = kw_thread_stack_unused(t);
    return KW_OK;
}

/* Index of the first used word of t's stack at or behind word i (word 0 is the overflow mark), looking at
 * `most` words at most. */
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

#define STACK_SCAN_WORDS 32u            /* per hold of the kernel lock: about 500 cycles on a Cortex-M0 */

/* Fills in stack_unused of a snapshot. The scan of a stack can be long, so it goes in slices. The thread is found again in
 * the list under each hold: one that has ended meanwhile is not touched, its number stays at what was counted so far. */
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
    } while (w == stop);                /* the slice was used up: go on */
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

/* ---- software timers --------------------------------------------------- */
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
        if (found) {                    /* before the unlock: behind it the owner may stop it and use its memory again */
            (void)kw_timer_stop_locked(found);
            n++;
        }
#if KW_CFG_NUM_CORES > 1
        /* Callbacks are interrupt code and short, so whose they are is not recorded: wait until none runs on
         * another core. One of the range may have started its timer again, so look once more. On one core a
         * thread that runs proves that no callback does. */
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
        return (uint32_t)(uintptr_t)cur->wait_data;     /* from timer_wake(): the timer may be gone */
    }
    s = t->status;
    t->status = 0;
    kw_unlock(key);
    return s;
}

/* ---- exports for loadable modules ------------------------------------------------------------------ */
#include <kw/kw_export.h>
KW_EXPORT_HEADER(kernel, "kw/kw.h");
KW_EXPORT_HEADER(kernel, "kw/kw_atomic.h");
KW_EXPORT_RULE(kernel, "nofollow kw_thread kw_mutex kw_node");     /* bookkeeping inside public objects */
KW_EXPORT_RULE(kernel, "const KW_CFG_TICK_HZ KW_CFG_PRIO_LEVELS"); /* in modules through KW_MS() and KW_PRIO_LOWEST */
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
#elif KW_CFG_MODULES                    /* the real functions, from the bodies in kw/kw.h */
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
