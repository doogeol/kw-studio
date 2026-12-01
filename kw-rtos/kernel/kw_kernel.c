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

struct kw_cpu kw_cpus[KW_CFG_NUM_CORES];
uint32_t kw_klock;

static kw_list_t ready_q[KW_CFG_PRIO_LEVELS];
static uint32_t ready_map;
static kw_list_t timeouts;
static kw_list_t all_threads;
static kw_tick_t kw_now;

__attribute__((weak)) void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)code;
    (void)thread;
    (void)kw_port_irq_save();
    for (;;)
        kw_port_cpu_relax();
}

/* ---- ready queue ------------------------------------------------------- */
static void ready_add(kw_thread_t *t, int at_head)
{
    kw_list_t *q = &ready_q[t->prio];
    kw_list_insert_before(at_head ? q->next : q, &t->node);
    ready_map |= 1u << t->prio;
}

static void ready_remove(kw_thread_t *t)
{
    kw_list_remove(&t->node);
    if (kw_list_empty(&ready_q[t->prio]))
        ready_map &= ~(1u << t->prio);
}

/* Best ready thread allowed to run on `core`, or NULL. */
static kw_thread_t *pick_next(uint32_t core)
{
    uint32_t map = ready_map;
    while (map) {
        uint32_t p = (uint32_t)__builtin_ctz(map);
        kw_node_t *n;
        for (n = ready_q[p].next; n != &ready_q[p]; n = n->next) {
            kw_thread_t *t = KW_CONTAINER(n, kw_thread_t, node);
            if (t->affinity & (1u << core))
                return t;
        }
        map &= ~(1u << p);
    }
    return NULL;
}

static void resched_core(uint32_t core)
{
    struct kw_cpu *cpu = &kw_cpus[core];
    if (cpu->resched)
        return;
    cpu->resched = 1;
    if (core == kw_port_core_id())
        kw_port_pend_switch();
    else
        kw_ipi_raise(core, KW_IPI_RESCHED);
}

/* A thread became ready: find the core that should run it, if any. Chooses
 * an allowed core running the least urgent thread (idle first). Cores that
 * already have a reschedule pending are skipped: they will pick the best
 * ready thread on their own. */
static void request_preempt(kw_thread_t *t)
{
    uint32_t self = kw_port_core_id();
    uint32_t best_prio = t->prio;
    int best = -1;
    uint32_t c;

    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        struct kw_cpu *cpu = &kw_cpus[c];
        uint32_t p;
        if (!cpu->online || cpu->resched || !(t->affinity & (1u << c)) ||
            cpu->current->sched_lock)
            continue;
        p = cpu->current->prio;
        if (p > best_prio || (best >= 0 && p == best_prio && c == self)) {
            best = (int)c;
            best_prio = p;
        }
    }
    if (best >= 0)
        resched_core((uint32_t)best);
}

/* A core only takes the one best thread when it reschedules. Anything it
 * passed over (including the thread it displaced) may still outrank what
 * another core is running: offer every such thread to the other cores.
 * Without this, a thread whose chosen core was taken by a more urgent one
 * would wait while a less urgent thread keeps running elsewhere. */
static void place_waiting(void)
{
    uint32_t map = ready_map;
    uint32_t least = 0, c;

    /* Priority value of the least urgent core still free to be signalled. */
    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        struct kw_cpu *cpu = &kw_cpus[c];
        if (cpu->online && !cpu->resched && !cpu->current->sched_lock &&
            cpu->current->prio > least)
            least = cpu->current->prio;
    }
    while (map) {
        uint32_t p = (uint32_t)__builtin_ctz(map);
        kw_node_t *n;
        if (p >= least)
            break;          /* nothing from here on can preempt anyone */
        for (n = ready_q[p].next; n != &ready_q[p]; n = n->next)
            request_preempt(KW_CONTAINER(n, kw_thread_t, node));
        map &= ~(1u << p);
    }
}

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
    ready_add(t, 0);
    request_preempt(t);
}

static void set_eff_prio(kw_thread_t *t, uint8_t prio)
{
    uint8_t old = t->prio;
    if (old == prio)
        return;
    if (t->state == KW_ST_READY) {
        ready_remove(t);
        t->prio = prio;
        ready_add(t, 0);
        request_preempt(t);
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
static void timeout_add(struct kw_timeout *to, kw_tick_t deadline)
{
    kw_node_t *n;
    to->deadline = deadline;
    to->active = 1;
    for (n = timeouts.next; n != &timeouts; n = n->next)
        if (KW_CONTAINER(n, struct kw_timeout, node)->deadline > deadline)
            break;
    kw_list_insert_before(n, &to->node);
}

static void timeout_cancel(struct kw_timeout *to)
{
    if (to->active) {
        kw_list_remove(&to->node);
        to->active = 0;
    }
}

/* ---- blocking ---------------------------------------------------------- */
kw_tick_t kw_now_locked(void) { return kw_now; }

void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t deadline)
{
    kw_thread_t *cur = kw_current();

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
    resched_core(kw_port_core_id());
}

void kw_wait_prepare(kw_list_t *q, uint32_t timeout)
{
    kw_wait_prepare_abs(q, timeout != KW_FOREVER, kw_now + timeout);
}

int kw_wait_commit(kw_key_t key)
{
    kw_thread_t *cur = kw_current();
    kw_unlock(key);             /* the context switch happens here */
    return cur->wait_result;
}

void kw_unblock(kw_thread_t *t, int result)
{
    if (t->waitq) {
        kw_list_remove(&t->node);
        t->waitq = NULL;
    }
    timeout_cancel(&t->timeout);
    t->blocked_on = NULL;
    t->wait_result = result;
    make_ready(t);
}

/* A dead thread is off every CPU: forget it and release its joiners. */
static void thread_reap(kw_thread_t *t)
{
    kw_list_remove(&t->all_node);
    while (!kw_list_empty(&t->joinq))
        kw_unblock(kw_waitq_first(&t->joinq), KW_OK);
}

/* ---- context switch ---------------------------------------------------- */
/* Called by the port with the outgoing context fully saved at `sp`.
 * Returns the context to resume on this core. */
void *kw_sched_swap(void *sp)
{
    kw_key_t key = kw_lock();
    uint32_t core = kw_port_core_id();
    struct kw_cpu *cpu = &kw_cpus[core];
    kw_thread_t *cur = cpu->current;
    kw_thread_t *idle = &cpu->idle;
    kw_thread_t *next;
    void *ret;
    int cur_ok;

    cur->sp = sp;
    cpu->resched = 0;
    if (cur->stack_base && cur->stack_base[0] != KW_STACK_MAGIC)
        kw_fatal_hook(1, cur);

    next = pick_next(core);
    /* May the current thread keep this core? Not if it stopped running or
     * was migrated away from this core. */
    cur_ok = cur->state == KW_ST_RUNNING &&
             (cur == idle || (cur->affinity & (1u << core)));
    if (cur_ok) {
        if (!next)
            next = cur;
        else if (cur != idle &&
                 (cur->sched_lock || next->prio > cur->prio ||
                  (next->prio == cur->prio && !cur->yield_req)))
            next = cur;
    } else if (!next) {
        next = idle;
    }

    if (next != cur) {
        int requeue = (cur != idle && cur->state == KW_ST_RUNNING);
        if (requeue) {
            cur->state = KW_ST_READY;
            if (cur->yield_req) {       /* slice used up or yielded */
                cur->slice_left = KW_CFG_TIME_SLICE_TICKS;
                ready_add(cur, 0);
            } else {                    /* preempted: keeps its turn */
                ready_add(cur, 1);
            }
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
        cpu->current = next;
        cpu->switches++;
        if (cur->state == KW_ST_DEAD)
            thread_reap(cur);   /* its context is no longer in use */
    }
    cur->yield_req = 0;
    place_waiting();
    ret = next->sp;
    kw_unlock(key);
    return ret;
}

/* ---- tick -------------------------------------------------------------- */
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
            kw_now = to->deadline;
        kw_list_remove(&to->node);
        to->active = 0;
        if (to->kind == KW_TO_THREAD) {
            kw_unblock(KW_CONTAINER(to, kw_thread_t, timeout), KW_ETIMEOUT);
        } else {
            kw_timer_t *tm = KW_CONTAINER(to, kw_timer_t, to);
            void (*cb)(void *) = tm->cb;
            void *arg = tm->arg;
            tm->status++;
            while (!kw_list_empty(&tm->waitq))
                kw_unblock(kw_waitq_first(&tm->waitq), KW_OK);
            if (tm->period)
                timeout_add(to, to->deadline + tm->period);
            if (cb) {
                kw_unlock(key);
                cb(arg);                /* callbacks run without the lock */
                key = kw_lock();
            }
        }
    }
    kw_now = target;
    return key;
}

void kw_tick_advance(uint32_t n)
{
    kw_key_t key = kw_lock();
    key = advance_locked(key, n);
    kw_unlock(key);
}

uint32_t kw_tick_next_timeout(void)
{
    kw_key_t key = kw_lock();
    uint32_t r = KW_FOREVER;
    if (!kw_list_empty(&timeouts)) {
        kw_tick_t d = KW_CONTAINER(timeouts.next, struct kw_timeout, node)->deadline;
        kw_tick_t diff = d > kw_now ? d - kw_now : 0;
        r = diff >= KW_FOREVER ? KW_FOREVER - 1u : (uint32_t)diff;
    }
    kw_unlock(key);
    return r;
}

uint64_t kw_uptime_ms(void)
{
    return kw_tick_get() * 1000u / KW_CFG_TICK_HZ;
}

void kw_busy_wait(uint32_t usec) { kw_port_busy_wait(usec); }

/* ---- interrupts, spinlocks, scheduler lock ----------------------------- */
uint32_t kw_irq_lock(void) { return (uint32_t)kw_port_irq_save(); }
void kw_irq_unlock(uint32_t key) { kw_port_irq_restore((kw_key_t)key); }
int kw_is_in_isr(void) { return kw_port_in_isr(); }

uint32_t kw_spin_lock(kw_spinlock_t *l)
{
    kw_key_t key = kw_port_irq_save();
    while (__atomic_exchange_n(&l->locked, 1u, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&l->locked, __ATOMIC_RELAXED))
            kw_port_cpu_relax();
    }
    return (uint32_t)key;
}

void kw_spin_unlock(kw_spinlock_t *l, uint32_t key)
{
    __atomic_store_n(&l->locked, 0u, __ATOMIC_RELEASE);
    kw_port_irq_restore((kw_key_t)key);
}

void kw_sched_lock(void)
{
    kw_key_t key;
    if (kw_port_in_isr())
        return;
    key = kw_lock();
    kw_current()->sched_lock++;
    kw_unlock(key);
}

void kw_sched_unlock(void)
{
    kw_key_t key;
    kw_thread_t *cur;
    if (kw_port_in_isr())
        return;
    key = kw_lock();
    cur = kw_current();
    if (cur->sched_lock && --cur->sched_lock == 0)
        resched_core(kw_port_core_id());    /* take any deferred preemption */
    kw_unlock(key);
}

void kw_tick_isr(void)
{
    kw_key_t key = kw_lock();
    uint32_t core = kw_port_core_id();
    kw_thread_t *cur;

    if (core == KW_CFG_TICK_CORE)
        key = advance_locked(key, 1);

    cur = kw_cpus[core].current;
    cur->run_ticks++;
#if KW_CFG_TIME_SLICE_TICKS > 0
    if (cur != &kw_cpus[core].idle && cur->state == KW_ST_RUNNING) {
        if (cur->slice_left)
            cur->slice_left--;
        if (cur->slice_left == 0) {
            cur->slice_left = KW_CFG_TIME_SLICE_TICKS;
            if (!kw_list_empty(&ready_q[cur->prio])) {
                cur->yield_req = 1;
                resched_core(core);
            }
        }
    }
#endif
    kw_unlock(key);
}

kw_tick_t kw_tick_get(void)
{
    kw_key_t key = kw_lock();
    kw_tick_t now = kw_now;
    kw_unlock(key);
    return now;
}

/* ---- kernel start ------------------------------------------------------ */
void kw_kernel_init(void)
{
    uint32_t i;

    kw_klock = 0;
    ready_map = 0;
    kw_now = 0;
    kw_list_init(&timeouts);
    kw_list_init(&all_threads);
    kw_smp_init();
    for (i = 0; i < KW_CFG_PRIO_LEVELS; i++)
        kw_list_init(&ready_q[i]);
    for (i = 0; i < KW_CFG_NUM_CORES; i++) {
        struct kw_cpu *cpu = &kw_cpus[i];
        kw_thread_t *idle = &cpu->idle;
        cpu->online = 0;
        cpu->resched = 0;
        cpu->switches = 0;
        cpu->current = idle;
        idle->suspend_req = 0;
        idle->sched_lock = 0;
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
}

void kw_kernel_start(void)
{
    struct kw_cpu *cpu;

    /* Interrupts stay masked until the port has set up the idle context. */
    (void)kw_lock();
    cpu = &kw_cpus[kw_port_core_id()];
    cpu->current = &cpu->idle;
    cpu->online = 1;
    cpu->resched = 1;
    kw_port_pend_switch();      /* pick up ready threads right after start */
    __atomic_store_n(&kw_klock, 0u, __ATOMIC_RELEASE);
    kw_port_start(&cpu->idle);
    for (;;) { }
}

void kw_idle_loop(void)
{
    for (;;)
        kw_port_idle();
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

    if (!t || !entry || !stack || words < 32 || prio >= KW_CFG_PRIO_LEVELS ||
        ((uintptr_t)stack & (sizeof(uint32_t) - 1)))
        return KW_EINVAL;
    if (KW_CFG_NUM_CORES < 32)
        affinity &= (1u << KW_CFG_NUM_CORES) - 1u;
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
    t->sched_lock = 0;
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
    t->sp = kw_port_stack_init(t, t->stack_base + words);

    key = kw_lock();
    kw_list_insert_before(&all_threads, &t->all_node);
    make_ready(t);
    kw_unlock(key);
    return KW_OK;
}

kw_thread_t *kw_thread_self(void)
{
    kw_key_t key = kw_port_irq_save();
    kw_thread_t *t = kw_current();
    kw_port_irq_restore(key);
    return t;
}

uint32_t kw_core_id(void)
{
    kw_key_t key = kw_port_irq_save();
    uint32_t core = kw_port_core_id();
    kw_port_irq_restore(key);
    return core;
}

void kw_thread_yield(void)
{
    kw_key_t key;
    if (kw_port_in_isr())
        return;
    key = kw_lock();
    kw_current()->yield_req = 1;
    resched_core(kw_port_core_id());
    kw_unlock(key);
}

int kw_thread_sleep(uint32_t ticks)
{
    kw_key_t key;
    if (kw_port_in_isr())
        return KW_EISR;
    if (ticks == 0) {
        kw_thread_yield();
        return KW_OK;
    }
    key = kw_lock();
    kw_wait_prepare(NULL, ticks);
    (void)kw_wait_commit(key);
    return KW_OK;
}

int kw_thread_sleep_until(kw_tick_t deadline)
{
    kw_key_t key;
    if (kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (deadline <= kw_now) {
        kw_unlock(key);
        return KW_OK;
    }
    kw_wait_prepare_abs(NULL, 1, deadline);
    (void)kw_wait_commit(key);
    return KW_OK;
}

void kw_thread_exit(void)
{
    kw_key_t key = kw_lock();
    kw_thread_t *cur = kw_current();
    if (cur->owned)
        kw_fatal_hook(2, cur);  /* exiting while holding a mutex */
    cur->state = KW_ST_DEAD;
    resched_core(kw_port_core_id());
    kw_unlock(key);
    for (;;)
        kw_port_cpu_relax();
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

    if (!t && kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (!t)
        t = kw_current();
    if (t->state == KW_ST_DEAD || t->state == KW_THREAD_INACTIVE ||
        t->prio == KW_PRIO_IDLE) {
        kw_unlock(key);
        return KW_EINVAL;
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
    if (kw_port_in_isr())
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

int kw_thread_abort(kw_thread_t *t)
{
    kw_key_t key;
    kw_mutex_t *m;

    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    if (!kw_port_in_isr() && t == kw_current()) {
        kw_unlock(key);
        kw_thread_exit();
    }
    if (t->prio == KW_PRIO_IDLE || t->state == KW_THREAD_INACTIVE) {
        kw_unlock(key);
        return KW_EINVAL;
    }
    if (t->state == KW_ST_DEAD) {
        kw_unlock(key);
        return KW_OK;
    }
    if (t->state == KW_ST_READY)
        ready_remove(t);
    if (t->waitq) {
        kw_list_remove(&t->node);
        t->waitq = NULL;
    }
    timeout_cancel(&t->timeout);
    kw_poll_cancel(t);
    m = t->blocked_on;
    t->blocked_on = NULL;
    t->state = KW_ST_DEAD;
    if (m && m->owner)
        kw_prio_update(m->owner);   /* it no longer lends its priority */
    if (t->cpu != KW_CPU_NONE)
        resched_core(t->cpu);       /* its core drops and reaps it */
    else
        thread_reap(t);
    kw_unlock(key);
    return KW_OK;
}

int kw_thread_wakeup(kw_thread_t *t)
{
    kw_key_t key;
    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    if (t->state == KW_ST_BLOCKED && !t->waitq && !t->poll_n)
        kw_unblock(t, KW_OK);
    kw_unlock(key);
    return KW_OK;
}

void kw_thread_set_data(kw_thread_t *t, void *data) { t->user_data = data; }
void *kw_thread_get_data(const kw_thread_t *t) { return t->user_data; }

/* ---- core migration ---------------------------------------------------- */
int kw_thread_set_affinity(kw_thread_t *t, uint32_t affinity)
{
    kw_key_t key;

    if (KW_CFG_NUM_CORES < 32)
        affinity &= (1u << KW_CFG_NUM_CORES) - 1u;
    if (!affinity)
        return KW_EINVAL;
    if (!t && kw_port_in_isr())
        return KW_EISR;
    key = kw_lock();
    if (!t)
        t = kw_current();
    if (t->prio == KW_PRIO_IDLE) {
        kw_unlock(key);
        return KW_EINVAL;
    }
    t->affinity = affinity;
    if (t->state == KW_ST_READY)
        request_preempt(t);     /* a newly allowed core may run it now */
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
static void fill_info(const kw_thread_t *t, kw_thread_info_t *info)
{
    info->thread = t;
    info->name = t->name;
    info->state = t->state;
    if (t->state == KW_ST_BLOCKED && !t->waitq && !t->poll_n)
        info->state = KW_THREAD_SLEEPING;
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
}

int kw_thread_state(const kw_thread_t *t)
{
    kw_thread_info_t info;
    if (!t)
        return KW_THREAD_INACTIVE;
    if (kw_thread_get_info(t, &info) != KW_OK)
        return KW_THREAD_INACTIVE;
    return info.state;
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

uint32_t kw_thread_list(kw_thread_info_t *buf, uint32_t max)
{
    kw_key_t key = kw_lock();
    uint32_t n = 0, i;
    kw_node_t *node;

    for (node = all_threads.next; node != &all_threads && n < max;
         node = node->next)
        fill_info(KW_CONTAINER(node, kw_thread_t, all_node), &buf[n++]);
    kw_unlock(key);
    for (i = 0; i < n; i++)
        buf[i].stack_unused = kw_thread_stack_unused(buf[i].thread);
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
    cpu = &kw_cpus[core];
    info->online = cpu->online;
    info->current = cpu->current == &cpu->idle ? NULL : cpu->current;
    info->current_name = cpu->current->name;
    info->switches = cpu->switches;
    info->idle_ticks = cpu->idle.run_ticks;
    kw_unlock(key);
    return KW_OK;
}

uint32_t kw_thread_stack_unused(const kw_thread_t *t)
{
    uint32_t words = t->stack_size / (uint32_t)sizeof(uint32_t);
    uint32_t i = 1;
    while (i < words && t->stack_base[i] == KW_STACK_FILL)
        i++;
    return (i - 1) * (uint32_t)sizeof(uint32_t);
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
    timeout_add(&t->to, kw_now + (delay ? delay : 1u));
    kw_unlock(key);
    return KW_OK;
}

int kw_timer_stop(kw_timer_t *t)
{
    kw_key_t key;
    if (!t)
        return KW_EINVAL;
    key = kw_lock();
    timeout_cancel(&t->to);
    t->period = 0;
    while (!kw_list_empty(&t->waitq))
        kw_unblock(kw_waitq_first(&t->waitq), KW_OK);
    kw_unlock(key);
    return KW_OK;
}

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
    if (!t->status && t->to.active && !kw_port_in_isr()) {
        kw_wait_prepare(&t->waitq, KW_FOREVER);
        (void)kw_wait_commit(key);
        key = kw_lock();
    }
    s = t->status;
    t->status = 0;
    kw_unlock(key);
    return s;
}
