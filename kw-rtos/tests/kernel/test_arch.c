/* The architecture layer on the simulated cores: results of the atomic operations, exclusion by lock words and by the
 * interrupt mask, interrupt lines. test_guard.c has the lock layer alone, without a kernel. */
#include <pthread.h>
#include <unistd.h>
#include "kw_test.h"
#include "kw_internal.h"
#include "kw_sim.h"
#include "kw_sim_bus.h"
#include <kw/kw_fault.h>
#include <kw/kw_work.h>

#define GET(x)    __atomic_load_n(&(x), __ATOMIC_SEQ_CST)
#define PUT(x, v) __atomic_store_n(&(x), (v), __ATOMIC_SEQ_CST)

static kw_thread_t th[4];
static uint32_t stacks[4][1024];

static void start(int i, void (*fn)(void *), uint32_t affinity)
{
    CHECK(kw_thread_create(&th[i], "t", fn, NULL, stacks[i], sizeof(stacks[i]), 10, affinity) == KW_OK);
}

/* The calling thread runs on these cores only, until stay(KW_AFFINITY_ANY). */
static void stay(uint32_t affinity)
{
    CHECK(kw_thread_set_affinity(NULL, affinity) == KW_OK);
}

/* ---- atomic operations ------------------------------------------------- */
static void test_semantics(void)
{
    static const uint32_t v[] = { 0, 1, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    kw_atomic_t bits[2] = { 0, 0 };
    uint32_t i, j, word = 0;

    for (i = 0; i < 5; i++)
        for (j = 0; j < 5; j++) {
            kw_atomic_t a = v[i];
            CHECK(kw_atomic_add(&a, v[j]) == v[i] && a == v[i] + v[j]);
            a = v[i];
            CHECK(kw_atomic_sub(&a, v[j]) == v[i] && a == v[i] - v[j]);
            a = v[i];
            CHECK(kw_atomic_or(&a, v[j]) == v[i] && a == (v[i] | v[j]));
            a = v[i];
            CHECK(kw_atomic_and(&a, v[j]) == v[i] && a == (v[i] & v[j]));
            a = v[i];
            CHECK(kw_atomic_xor(&a, v[j]) == v[i] && a == (v[i] ^ v[j]));
            a = v[i];
            CHECK(kw_atomic_xchg(&a, v[j]) == v[i] && a == v[j]);
            a = v[i];
            CHECK(kw_atomic_cas(&a, v[j], 5u) == (v[i] == v[j]) && a == (v[i] == v[j] ? 5u : v[i]));
            a = v[i];
            CHECK(kw_atomic_rmw(&a, 0xFF00FF00u, 0x0F0F0F0Fu, 3u) == v[i] &&
                  a == ((v[i] & 0xFF00FF00u) ^ 0x0F0F0F0Fu) + 3u);
            a = v[i];
            CHECK(kw_atomic_cas_val(&a, v[j], 9u) == v[i] && kw_atomic_load(&a) == (v[i] == v[j] ? 9u : v[i]));
            kw_atomic_set(&a, v[j]);
            CHECK(kw_atomic_get(&a) == v[j]);
            CHECK(kw_atomic_inc(&a) == v[j] && kw_atomic_dec(&a) == v[j] + 1u && a == v[j]);
        }
    CHECK(!kw_atomic_test_and_set_bit(bits, 33) && kw_atomic_test_bit(bits, 33) && bits[0] == 0 && bits[1] == 2u);
    CHECK(kw_atomic_test_and_clear_bit(bits, 33) && !kw_atomic_test_bit(bits, 33));
    kw_atomic_set_bit(bits, 31);
    CHECK(bits[0] == 0x80000000u && bits[1] == 0);
    kw_atomic_clear_bit(bits, 31);
    CHECK(!bits[0] && !bits[1]);
    CHECK(kw_atomic_tas(&word) == 0 && word == 1 && kw_atomic_tas(&word) == 1 && word == 1);
    kw_atomic_release(&word);
    CHECK(word == 0);
}

#if KW_CFG_MODULES
/* What a loadable module calls. With one core the code of the firmware has the bodies in place, and these addresses are those
 * of real functions made from the same text; else both are one function. */
static uint32_t (*volatile const m_load)(const kw_atomic_t *) = kw_atomic_load;
static uint32_t (*volatile const m_rmw)(kw_atomic_t *, uint32_t, uint32_t, uint32_t) = kw_atomic_rmw;
static uint32_t (*volatile const m_cas)(kw_atomic_t *, uint32_t, uint32_t) = kw_atomic_cas_val;
static uint32_t (*volatile const m_irq_lock)(void) = kw_irq_lock;
static void (*volatile const m_irq_unlock)(uint32_t) = kw_irq_unlock;
static int (*volatile const m_in_isr)(void) = kw_is_in_isr;
static uint32_t (*volatile const m_spin_lock)(kw_spinlock_t *) = kw_spin_lock;
static void (*volatile const m_spin_unlock)(kw_spinlock_t *, uint32_t) = kw_spin_unlock;
static kw_thread_t *(*volatile const m_self)(void) = kw_thread_self;
static volatile int seen_in_isr;
static kw_thread_t *volatile self_in_isr;

static void isr_ask(void *arg)
{
    (void)arg;
    seen_in_isr = m_in_isr() && kw_is_in_isr();
    self_in_isr = m_self();
}

static void *isr_asker(void *arg)
{
    kw_sim_isr(0, isr_ask, arg);
    return NULL;
}

static void test_module_calls(void)
{
    static const uint32_t v[] = { 0, 1, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu };
    kw_spinlock_t l = { 0 };
    uint32_t i, j, key, key2;
    pthread_t p;

    for (i = 0; i < 5; i++)
        for (j = 0; j < 5; j++) {
            kw_atomic_t a = v[i], b = v[i];

            CHECK(m_rmw(&a, 0xFF00FF00u, v[j], 3u) == kw_atomic_rmw(&b, 0xFF00FF00u, v[j], 3u) && a == b && m_load(&a) == b);
            CHECK(m_cas(&a, v[j], 7u) == kw_atomic_cas_val(&b, v[j], 7u) && a == b);
        }
    CHECK(m_self() == kw_thread_self() && m_self() != NULL && !m_in_isr() && !kw_is_in_isr());
    /* The key of one form goes to the other one, and pairs nest. */
    key = m_irq_lock();
    key2 = kw_spin_lock(&l);
    CHECK(KW_ARCH_KEY_UNMASKED(key) && !KW_ARCH_KEY_UNMASKED(key2));
    m_spin_unlock(&l, key2);
    key2 = kw_irq_lock();
    CHECK(!KW_ARCH_KEY_UNMASKED(key2));
    m_irq_unlock(key2);
    kw_irq_unlock(key);
    key = m_spin_lock(&l);
    CHECK(KW_ARCH_KEY_UNMASKED(key));
    kw_spin_unlock(&l, key);
    key = kw_irq_lock();
    CHECK(KW_ARCH_KEY_UNMASKED(key));
    kw_irq_unlock(key);
    CHECK(pthread_create(&p, NULL, isr_asker, NULL) == 0);      /* a handler comes from a host thread */
    (void)pthread_join(p, NULL);
    CHECK(seen_in_isr && self_in_isr != NULL);
}
#endif

/* Four threads and handlers on every core add to one word and, under a spinlock, to a plain one. The handlers come from a
 * host thread: with one core, too, they meet a thread in the middle of an operation. */
#define ADDS 20000u
static kw_atomic_t sum, finished;
static uint32_t plain, isr_adds;
static kw_spinlock_t sl;

static void adder(void *arg)
{
    uint32_t i, key;

    (void)arg;
    for (i = 0; i < ADDS; i++) {
        (void)kw_atomic_inc(&sum);
        key = kw_spin_lock(&sl);
        plain = plain + 1;
        kw_spin_unlock(&sl, key);
    }
    (void)kw_atomic_inc(&finished);
}

static void isr_add(void *arg)
{
    uint32_t key;

    (void)arg;
    (void)kw_atomic_inc(&sum);
    key = kw_spin_lock(&sl);
    plain = plain + 1;
    kw_spin_unlock(&sl, key);
    isr_adds++;                 /* only one host thread calls this */
}

static void *isr_adder(void *arg)
{
    uint32_t c = 0;

    (void)arg;
    while (kw_atomic_get(&finished) != 4u) {
        kw_sim_isr(c, isr_add, NULL);
        c = (c + 1u) % NCORES;
    }
    return NULL;
}

static void test_parallel(void)
{
    pthread_t p;
    uint32_t i;

    CHECK(pthread_create(&p, NULL, isr_adder, NULL) == 0);
    for (i = 0; i < 4; i++)
        start((int)i, adder, KW_AFFINITY_ANY);
    for (i = 0; i < 4; i++)
        CHECK(kw_thread_join(&th[i], KW_FOREVER) == KW_OK);
    (void)pthread_join(p, NULL);
    CHECK(isr_adds > 0);
    CHECK(sum == 4u * ADDS + isr_adds && plain == 4u * ADDS + isr_adds);
}

/* A store of one core while another one adds: a store that falls between the load and the store of an emulated add would
 * be lost, and the word would show a value from before the store. The host shows it rarely: the proof is the image
 * kern_setrace on the emulator, which has a control with a plain store. */
static kw_atomic_t set_word;
static uint32_t stop_add;

static void set_adder(void *arg)
{
    (void)arg;
    while (!GET(stop_add))
        (void)kw_atomic_add(&set_word, 1u);
}

static void test_set_against_add(void)
{
    uint32_t i, lost = 0;

    if (NCORES < 2)
        return;
    stay(KW_CORE(0));
    start(0, set_adder, 1u << (NCORES - 1));
    for (i = 1; i <= 20000u; i++) {
        kw_atomic_set(&set_word, i << 16);
        lost += kw_atomic_get(&set_word) < (i << 16);
    }
    PUT(stop_add, 1);
    CHECK(kw_thread_join(&th[0], KW_FOREVER) == KW_OK);
    CHECK(lost == 0);
    stay(KW_AFFINITY_ANY);
}

/* A work item that is submitted again and again while its handler starts. A submission that returns 0 joins the run that
 * has not begun: the handler must see what was written before it. */
static uint32_t work_data, work_runs, work_seen;

static void work_fn(kw_work_t *w)
{
    (void)w;
    work_seen = kw_arch_load(&work_data);
    (void)kw_atomic_inc(&work_runs);
}

static void test_work_resubmit(void)
{
    static uint32_t stack[1024];
    static kw_workq_t wq;
    static kw_work_t work;
    uint32_t n = 1, run, lost = 0;

    CHECK(kw_workq_start(&wq, "wq", stack, sizeof(stack), 9, 1u << (NCORES - 1)) == KW_OK);
    kw_work_init(&work, work_fn);
    stay(KW_CORE(0));
    CHECK(kw_work_submit(&wq, &work) == 1);
    for (run = 1; run <= 10000u; run++) {
        uint32_t joined = 0;
        for (;;) {
            kw_arch_store(&work_data, ++n);
            if (kw_work_submit(&wq, &work))
                break;                              /* run number `run` has begun, this one is the next */
            joined = n;
        }
        while (kw_atomic_get(&work_runs) < run)
            kw_arch_cpu_relax();
        lost += kw_arch_load(&work_seen) < joined;
    }
    CHECK(lost == 0);
    CHECK(kw_workq_flush(&wq, KW_FOREVER) == KW_OK);
    CHECK(kw_thread_abort(&wq.thread) == KW_OK && kw_thread_join(&wq.thread, KW_FOREVER) == KW_OK);
    stay(KW_AFFINITY_ANY);
}

/* A ring between two cores that run at full speed. Without its barriers an index is seen before the data behind it, or
 * the space is used again before the old data has been read. */
#define RING_WORDS 400000u
static kw_ring_t ring;
static uint32_t ring_bad, ring_got;

static void ring_reader(void *arg)
{
    uint32_t v[3], n, i;

    (void)arg;
    while (ring_got < RING_WORDS) {
        n = kw_ring_get(&ring, v, sizeof(v)) / sizeof(v[0]);
        for (i = 0; i < n; i++)
            ring_bad += v[i] != ring_got++;
        if (!n)
            kw_arch_cpu_relax();
    }
}

/* The same in place. The buffer holds whole words, so a span does, too. */
static void ring_span_reader(void *arg)
{
    const uint32_t *v;
    uint32_t n, i;

    (void)arg;
    while (ring_got < RING_WORDS) {
        v = kw_ring_span(&ring, &n);
        for (i = 0; i < n / sizeof(v[0]); i++)
            ring_bad += v[i] != ring_got++;
        (void)kw_ring_skip(&ring, n);
        if (!n)
            kw_arch_cpu_relax();
    }
}

/* Somebody who is neither of the two sides and asks how full the ring is. */
static uint32_t ring_asked, ring_wrong;
static void ring_observer(void *arg)
{
    uint32_t most = *(const uint32_t *)arg;

    while (__atomic_load_n(&ring_got, __ATOMIC_RELAXED) < RING_WORDS) {
        ring_wrong += kw_ring_used(&ring) > most;
        ring_asked++;
    }
}

static void test_ring_observer(void)
{
    static uint32_t buf[16], most = sizeof(buf);
    uint32_t i;

    if (NCORES < 3)
        return;
    ring_got = ring_bad = ring_asked = ring_wrong = 0;
    CHECK(kw_ring_init(&ring, buf, sizeof(buf)) == KW_OK);
    stay(KW_CORE(0));
    start(0, ring_reader, KW_CORE(NCORES - 1));
    CHECK(kw_thread_create(&th[1], "asks", ring_observer, &most, stacks[1], sizeof(stacks[1]), 10, KW_CORE(1)) == KW_OK);
    for (i = 0; i < RING_WORDS; )
        i += kw_ring_put(&ring, &i, sizeof(i)) == sizeof(i);
    CHECK(kw_thread_join(&th[0], KW_FOREVER) == KW_OK && kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
    CHECK(ring_got == RING_WORDS && ring_bad == 0);
    CHECK(ring_asked > 0 && ring_wrong == 0);
    stay(KW_AFFINITY_ANY);
}

static void test_ring_order(void)
{
    static uint32_t buf[1024];
    uint32_t i;

    if (NCORES < 2)
        return;
    CHECK(kw_ring_init(&ring, buf, sizeof(buf)) == KW_OK);
    stay(KW_CORE(0));
    start(0, ring_reader, 1u << (NCORES - 1));
    for (i = 0; i < RING_WORDS; )
        i += kw_ring_put(&ring, &i, sizeof(i)) == sizeof(i);
    CHECK(kw_thread_join(&th[0], KW_FOREVER) == KW_OK);
    CHECK(ring_got == RING_WORDS && ring_bad == 0);
    ring_got = 0;
    start(1, ring_span_reader, 1u << (NCORES - 1));
    for (i = 0; i < RING_WORDS; )
        i += kw_ring_put(&ring, &i, sizeof(i)) == sizeof(i);
    CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
    CHECK(ring_got == RING_WORDS && ring_bad == 0);
    stay(KW_AFFINITY_ANY);
}

/* ---- calls between cores ------------------------------------------------ */
static _Alignas(256) uint32_t call_data[NCORES][64];     /* a cache line each: only then can stores overtake each other */
static uint32_t call_arg;

static void call_fn(void *arg)          /* interrupts masked; plain accesses: the call orders them */
{
    call_data[kw_arch_core_id()][0] += *(uint32_t *)arg;
}

static void test_smp_call_data(void)
{
    uint32_t i, c, bad = 0, all = 0xFFFFFFFFu >> (32 - NCORES);

    CHECK(kw_smp_call(0, call_fn, &call_arg) == KW_EINVAL);
#if NCORES < 32
    CHECK(kw_smp_call(1u << NCORES, call_fn, &call_arg) == KW_EINVAL);     /* no such core */
#endif
    CHECK(call_data[0][0] == 0);
    for (i = 1; i <= 2000u; i++) {
        call_arg = i;
        CHECK(kw_smp_call(i & 1u ? KW_AFFINITY_ANY : all, call_fn, &call_arg) == KW_OK);
        for (c = 0; c < NCORES; c++)
            bad += call_data[c][0] != i * (i + 1u) / 2u;   /* once on every core, done, with this argument */
    }
    CHECK(bad == 0);
}

/* The call returns when every core is done, not when every core has begun; fn runs with interrupts masked, on the cores
 * that got the interrupt too (kern_app_* on the emulator: a handler of the simulation always has them masked); and where the
 * caller cannot wait nothing is started. */
static uint32_t slow_done;

static void slow_fn(void *arg)
{
    volatile uint32_t spin;

    for (spin = 0; spin < 3000000u; spin++) { }
    (void)__atomic_add_fetch((uint32_t *)arg, 1, __ATOMIC_SEQ_CST);
}

static void test_smp_call_complete(void)
{
    uint32_t key;

    CHECK(kw_smp_call(KW_AFFINITY_ANY, slow_fn, &slow_done) == KW_OK);
    CHECK(GET(slow_done) == NCORES);
    key = kw_irq_lock();
    CHECK(kw_smp_call(KW_AFFINITY_ANY, slow_fn, &slow_done) == KW_EISR);
    kw_irq_unlock(key);
    CHECK(GET(slow_done) == NCORES);
}

/* A thread is ended inside kw_smp_call(). Its argument is on its stack, so it may not be gone before the function is done;
 * and the next call must work. While the function runs, core 1 is in a handler: the simulation has no ticks then. */
#if KW_CFG_NUM_CORES > 2
static uint32_t held_in, held_go, held_arg;

static void held_fn(void *arg)
{
    PUT(held_in, 1);
    while (!GET(held_go))
        kw_arch_cpu_relax();
    PUT(held_arg, *(uint32_t *)arg);
}

static void held_caller(void *arg)
{
    uint32_t mine = 0x600Du;

    (void)arg;
    (void)kw_smp_call(KW_CORE(1), held_fn, &mine);
    PUT(held_in, 99);                       /* not reached by a caller that is ended in the call */
}

static void core_user(void *arg)
{
    (void)arg;
    while (!GET(held_go))
        (void)kw_tick_get();                /* on the host a thread can be preempted only in a call */
}

static void urgent(void (*fn)(void *))      /* th[1], on the core of the caller */
{
    CHECK(kw_thread_create(&th[1], "t", fn, NULL, stacks[1], sizeof(stacks[1]), 5, KW_CORE(2)) == KW_OK);
}

#define UNTIL(cond) do { while (!(cond)) usleep(50); } while (0)

/* Could the thread be ended if it had faulted just now? */
static int could_end(kw_thread_t *t)
{
    static kw_fault_info_t f;

    memset(&f, 0, sizeof(f));
    f.thread = t;
    f.from_thread = f.frame_valid = 1;
    f.sp = (uint32_t)(uintptr_t)t->stack_base + t->stack_size / 2u;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_HALT);     /* what kw_fault_hook() of the kernel wants */
    CHECK(!f.stack_overflow);
    return f.recoverable;
}

static void test_smp_call_abort(void)
{
    enum { WAITS, PREEMPTED, SUSPENDED, QUEUED, WAYS } way;
    uint32_t i;

    stay(KW_CORE(0));
    for (way = WAITS; way < WAYS; way++) {
        held_in = held_go = held_arg = 0;
        start(0, held_caller, KW_CORE(2));
        UNTIL(GET(held_in));
        if (way == PREEMPTED) {
            urgent(core_user);
            UNTIL(kw_thread_state(&th[0]) == KW_THREAD_READY);
        }
        if (way == SUSPENDED) {
            CHECK(kw_thread_suspend(&th[0]) == KW_OK);
            UNTIL(GET(th[0].cpu) == KW_CPU_NONE);
        }
        if (way == QUEUED) {                /* the second caller has not begun: it goes at once */
            urgent(held_caller);
            UNTIL(kw_thread_state(&th[1]) == KW_THREAD_BLOCKED);
            CHECK(kw_thread_abort(&th[1]) == KW_OK);
            UNTIL(kw_thread_join(&th[1], KW_NO_WAIT) == KW_OK);
        }
        CHECK(!could_end(&th[0]));          /* other cores still use what lies on its stack */
        CHECK(could_end(kw_thread_self()));
        CHECK(kw_thread_abort(&th[0]) == KW_OK);
        usleep(5000);
        CHECK(kw_thread_join(&th[0], KW_NO_WAIT) == KW_EAGAIN);
        PUT(held_go, 1);
        CHECK(kw_thread_join(&th[0], KW_FOREVER) == KW_OK);
        CHECK(GET(held_arg) == 0x600Du && GET(held_in) == 1u);
        if (way == PREEMPTED)
            CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
        start(2, held_caller, KW_CORE(2));  /* held_go is 1: it only has to come through */
        CHECK(kw_thread_join(&th[2], KW_FOREVER) == KW_OK);
        CHECK(GET(held_in) == 99u);
    }
    for (i = 0; i < 200u; i++) {            /* the abort meets the way into the call, too */
        held_in = held_arg = 0;
        start(0, held_caller, KW_CORE(2));
        kw_busy_wait(i % 40u);
        CHECK(kw_thread_abort(&th[0]) == KW_OK);
        CHECK(kw_thread_join(&th[0], KW_FOREVER) == KW_OK);
        CHECK(GET(held_arg) == (GET(held_in) ? 0x600Du : 0u));
    }
    CHECK(kw_smp_call(KW_AFFINITY_ANY, call_fn, &call_arg) == KW_OK);
    stay(KW_AFFINITY_ANY);
}
#endif

/* ---- masking ------------------------------------------------------------ */
/* Two host threads raise interrupts on the core of the runner. No handler may run while the runner has them masked, and
 * never two at once. */
static uint32_t in_isr, overlap, isr_runs;
static int inject;

static void slow_isr(void *arg)
{
    (void)arg;
    if (__atomic_add_fetch(&in_isr, 1, __ATOMIC_SEQ_CST) != 1)
        PUT(overlap, 1);
    usleep(50);
    (void)__atomic_sub_fetch(&in_isr, 1, __ATOMIC_SEQ_CST);
    (void)__atomic_add_fetch(&isr_runs, 1, __ATOMIC_SEQ_CST);
}

static void *injector(void *arg)
{
    while (GET(inject)) {
        kw_sim_isr((uint32_t)(uintptr_t)arg, slow_isr, NULL);
        usleep(50);                 /* waiting handlers and the thread get the core in no order: leave it a gap */
    }
    return NULL;
}

static void test_masking(void)
{
    pthread_t p[2];
    uint32_t core = NCORES - 1, i, key, before;

    stay(1u << core);
    PUT(inject, 1);
    for (i = 0; i < 2; i++)
        CHECK(pthread_create(&p[i], NULL, injector, (void *)(uintptr_t)core) == 0);
    for (i = 0; i < 40; i++) {
        key = kw_irq_lock();
        before = GET(isr_runs);
        CHECK(GET(in_isr) == 0);                    /* the mask waited for the one that ran */
        usleep(300);
        CHECK(GET(isr_runs) == before && GET(in_isr) == 0);
        kw_irq_unlock(key);
        usleep(100);
    }
    for (i = 0; i < 2000 && GET(isr_runs) <= 10u; i++)      /* unmasked: they do run */
        usleep(1000);
    PUT(inject, 0);
    for (i = 0; i < 2; i++)
        (void)pthread_join(p[i], NULL);
    CHECK(!overlap);
    CHECK(isr_runs > 10u);
    stay(KW_AFFINITY_ANY);
}

/* ---- interrupt lines ---------------------------------------------------- */
#if KW_CFG_DRIVER_MODEL                 /* the driver core masks and counts a line that no driver serves */
#include <kw/device.h>
#define RUNS() GET(kw_irq_spurious)
#else                                   /* without it the port calls this one, which also looks at the context */
static uint32_t line_runs;
void kw_irq_dispatch(uint32_t line)
{
    CHECK((line == 5u || line == 6u) && kw_is_in_isr() && kw_arch_core_id() == KW_CFG_IRQ_CORE);
    kw_arch_irq_disable(line);
    (void)__atomic_add_fetch(&line_runs, 1, __ATOMIC_SEQ_CST);
}
#define RUNS() GET(line_runs)
#endif

static uint32_t line_of(uint32_t i) { return 5u + (i & 1u); }

/* Delivery number n has been made and its handler, that of line l, has returned. */
static int wait_runs(uint32_t n, uint32_t l)
{
    int i;

    for (i = 0; i < 2000 && RUNS() != n; i++)
        (void)kw_thread_sleep(1);
    kw_arch_irq_sync(l);                        /* the line is masked after the count */
    return RUNS() == n;
}

static void test_lines(void)
{
    uint32_t key, c, n = RUNS(), i, after;

    kw_sim_irq_raise(5);                                    /* disabled: stays latched */
    (void)kw_thread_sleep(5);
    CHECK(RUNS() == n);
    CHECK(kw_arch_irq_enable(5, 1) == KW_OK && wait_runs(++n, 5));
    for (c = 0; c < NCORES; c++) {
        stay(1u << c);
        for (i = 0; i < 50; i++) {
            CHECK(kw_arch_irq_enable(line_of(i), 1) == KW_OK);
            key = kw_spin_lock(&sl);
            if ((i & 2u) != 0u)
                kw_arch_irq_pend(line_of(i));               /* a request of software, or */
            else
                kw_sim_irq_raise(line_of(i));               /* as the model of a device would, masked */
            CHECK(c != KW_CFG_IRQ_CORE || RUNS() == n);     /* latched only */
            kw_spin_unlock(&sl, key);
            CHECK(c != KW_CFG_IRQ_CORE || RUNS() == n + 1u);        /* taken at the unlock, not some time later */
            CHECK(wait_runs(++n, line_of(i)));              /* exactly once */
        }
        for (i = 0; i < 200; i++) {
            CHECK(kw_arch_irq_enable(line_of(i), 1) == KW_OK);
            kw_sim_irq_raise(line_of(i));
            kw_arch_irq_disable(line_of(i));
            kw_arch_irq_sync(line_of(i));
            after = RUNS();
            usleep(20);
            CHECK(RUNS() == after);                         /* no handler runs or starts after the sync */
        }
        n = RUNS();                                         /* both lines are off, their latches may be set */
        for (i = 0; i < 2; i++) {
            kw_sim_irq_raise(line_of(i));
            CHECK(kw_arch_irq_enable(line_of(i), 1) == KW_OK && wait_runs(++n, line_of(i)));
        }
    }
    /* The thread on the interrupt core makes no kernel call: the line interrupts it all the same, at the next tick. */
    stay(KW_CORE(KW_CFG_IRQ_CORE));
    CHECK(kw_arch_irq_enable(5, 1) == KW_OK);
    kw_sim_irq_raise(5);
    for (i = 0; i < 2000u && RUNS() == n; i++)
        usleep(1000);
    CHECK(RUNS() == n + 1u);
    CHECK(kw_sim_violations == 0);
    stay(KW_AFFINITY_ANY);
}

KW_TESTS_BEGIN
    KW_TEST(test_semantics)
#if KW_CFG_MODULES
    KW_TEST(test_module_calls)
#endif
    KW_TEST(test_parallel)
    KW_TEST(test_set_against_add)
    KW_TEST(test_work_resubmit)
    KW_TEST(test_ring_order)
    KW_TEST(test_ring_observer)
    KW_TEST(test_smp_call_data)
    KW_TEST(test_smp_call_complete)
#if KW_CFG_NUM_CORES > 2
    KW_TEST(test_smp_call_abort)
#endif
    KW_TEST(test_masking)
    KW_TEST(test_lines)
KW_TESTS_END
