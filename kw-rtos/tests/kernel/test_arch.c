/* The architecture layer on the simulated cores: results of the atomic operations, exclusion by lock words and by the
 * interrupt mask, interrupt lines. test_guard.c has the lock layer alone, without a kernel.
 * 모의 코어에서 아키텍처 계층을 시험한다. 원자 연산 결과, 잠금 워드와 인터럽트 마스크의 상호 배제, 인터럽트 라인을 확인한다.
 * test_guard.c에서는 커널 없이 잠금 계층만 시험한다. */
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

/* The calling thread runs on these cores only, until stay(KW_AFFINITY_ANY).
 * stay(KW_AFFINITY_ANY)까지 호출 스레드는 이 코어들에서만 실행된다. */
static void stay(uint32_t affinity)
{
    CHECK(kw_thread_set_affinity(NULL, affinity) == KW_OK);
}

/* ---- atomic operations -------------------------------------------------
 * 원자 연산 */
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
 * of real functions made from the same text; else both are one function.
 * 로드 가능한 모듈이 호출하는 함수다. 단일 코어에서는 펌웨어 코드가 본문을 인라인으로 쓰고 이 주소들은 같은 소스에서 만든 실제
 * 함수를 가리킨다. 그 외에는 둘 다 같은 함수다. */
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
    /* The key of one form goes to the other one, and pairs nest.
     * 한 형식의 키를 다른 형식에 넘기며 쌍을 중첩한다. */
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
    CHECK(pthread_create(&p, NULL, isr_asker, NULL) == 0);      /* a handler comes from a host thread
                                                                 * 호스트 스레드에서 핸들러가 실행된다 */
    (void)pthread_join(p, NULL);
    CHECK(seen_in_isr && self_in_isr != NULL);
}
#endif

/* Four threads and handlers on every core add to one word and, under a spinlock, to a plain one. The handlers come from a
 * host thread: with one core, too, they meet a thread in the middle of an operation.
 * 스레드 4개와 모든 코어의 핸들러가 한 워드에 더하고 스핀락을 잡고 일반 워드에도 더한다. 호스트 스레드가 핸들러를 실행하므로
 * 단일 코어에서도 스레드의 연산 도중에 끼어든다. */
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
    isr_adds++;                 /* only one host thread calls this / 호스트 스레드 하나만 호출한다 */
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
 * kern_setrace on the emulator, which has a control with a plain store.
 * 한 코어가 더하는 동안 다른 코어가 저장한다. 덧셈을 모의하는 읽기와 쓰기 사이에 저장하면 그 값이 유실되고 이전 값이 워드에
 * 나타날 수 있다. 호스트에서는 드물어 에뮬레이터의 kern_setrace 이미지로 입증한다. 일반 저장을 쓰는 대조군도 있다. */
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
 * has not begun: the handler must see what was written before it.
 * 핸들러가 시작되는 동안 같은 작업 항목을 반복 제출한다. 제출이 0을 반환하면 아직 시작하지 않은 실행에 합류한다. 핸들러는 제출
 * 전에 쓴 내용을 볼 수 있어야 한다. */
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
                break;                              /* run number `run` has begun, this one is the next
                                                     * `run`번째 실행이 시작됐고 이번이 그다음이다 */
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
 * the space is used again before the old data has been read.
 * 코어 두 개가 최대 속도로 사용하는 링이다. 배리어가 없으면 데이터보다 인덱스가 먼저 보이거나 기존 데이터를 읽기 전에 공간을
 * 재사용하게 된다. */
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

/* The same in place. The buffer holds whole words, so a span does, too.
 * 같은 작업을 제자리에서 한다. 버퍼가 워드 단위이므로 각 연속 구간도 그렇다. */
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

/* Somebody who is neither of the two sides and asks how full the ring is.
 * 양쪽 어디에도 속하지 않는 주체가 링이 얼마나 찼는지 묻는다. */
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

/* ---- calls between cores ------------------------------------------------
 * 코어 간 호출 */
static _Alignas(256) uint32_t call_data[NCORES][64];     /* a cache line each: only then can stores overtake each other
                                                          * 각각 캐시 라인 하나를 써야 저장 순서가 뒤바뀔 수 있다 */
static uint32_t call_arg;

static void call_fn(void *arg)          /* interrupts masked; plain accesses: the call orders them
                                         * 인터럽트를 마스킹하고 일반 접근을 쓴다. 호출이 접근 순서를 보장한다 */
{
    call_data[kw_arch_core_id()][0] += *(uint32_t *)arg;
}

static void test_smp_call_data(void)
{
    uint32_t i, c, bad = 0, all = 0xFFFFFFFFu >> (32 - NCORES);

    CHECK(kw_smp_call(0, call_fn, &call_arg) == KW_EINVAL);
#if NCORES < 32
    CHECK(kw_smp_call(1u << NCORES, call_fn, &call_arg) == KW_EINVAL);     /* no such core / 그런 코어는 없다 */
#endif
    CHECK(call_data[0][0] == 0);
    for (i = 1; i <= 2000u; i++) {
        call_arg = i;
        CHECK(kw_smp_call(i & 1u ? KW_AFFINITY_ANY : all, call_fn, &call_arg) == KW_OK);
        for (c = 0; c < NCORES; c++)
            bad += call_data[c][0] != i * (i + 1u) / 2u;   /* once on every core, done, with this argument
                                                            * 모든 코어에서 이 인수로 한 번씩 완료했다 */
    }
    CHECK(bad == 0);
}

/* The call returns when every core is done, not when every core has begun; fn runs with interrupts masked, on the cores
 * that got the interrupt too (kern_app_* on the emulator: a handler of the simulation always has them masked); and where the
 * caller cannot wait nothing is started.
 * 모든 코어가 시작한 시점이 아니라 모두 끝난 뒤에 호출이 복귀한다. 인터럽트를 받은 코어까지 모두 인터럽트를 마스킹한 채 fn을
 * 실행한다(에뮬레이터에서는 kern_app_*로 확인한다. 시뮬레이션 핸들러는 항상 마스킹 상태다). 호출자가 기다릴 수 없을 때는
 * 아무것도 시작하지 않는다. */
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
 * and the next call must work. While the function runs, core 1 is in a handler: the simulation has no ticks then.
 * kw_smp_call() 안에서 스레드가 종료된다. 인수가 스택에 있으므로 함수가 끝날 때까지 스레드가 사라지면 안 되고 다음 호출도
 * 동작해야 한다. 함수 실행 중 코어 1이 핸들러 안에 있어 시뮬레이션에서 틱이 발생하지 않는다. */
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
    PUT(held_in, 99);                       /* not reached by a caller that is ended in the call
                                             * 호출 도중 종료된 호출자는 여기까지 오지 않는다 */
}

static void core_user(void *arg)
{
    (void)arg;
    while (!GET(held_go))
        (void)kw_tick_get();                /* on the host a thread can be preempted only in a call
                                             * 호스트에서는 호출 안에서만 스레드를 선점할 수 있다 */
}

static void urgent(void (*fn)(void *))      /* th[1], on the core of the caller / 호출자와 같은 코어의 th[1] */
{
    CHECK(kw_thread_create(&th[1], "t", fn, NULL, stacks[1], sizeof(stacks[1]), 5, KW_CORE(2)) == KW_OK);
}

#define UNTIL(cond) do { while (!(cond)) usleep(50); } while (0)

/* Could the thread be ended if it had faulted just now?
 * 지금 폴트가 났다면 이 스레드를 종료할 수 있었을까? */
static int could_end(kw_thread_t *t)
{
    static kw_fault_info_t f;

    memset(&f, 0, sizeof(f));
    f.thread = t;
    f.from_thread = f.frame_valid = 1;
    f.sp = (uint32_t)(uintptr_t)t->stack_base + t->stack_size / 2u;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_HALT);     /* what kw_fault_hook() of the kernel wants
                                                         * 커널의 kw_fault_hook()이 요구하는 것 */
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
        if (way == QUEUED) {                /* the second caller has not begun: it goes at once
                                             * 두 번째 호출자는 시작 전이므로 즉시 종료된다 */
            urgent(held_caller);
            UNTIL(kw_thread_state(&th[1]) == KW_THREAD_BLOCKED);
            CHECK(kw_thread_abort(&th[1]) == KW_OK);
            UNTIL(kw_thread_join(&th[1], KW_NO_WAIT) == KW_OK);
        }
        CHECK(!could_end(&th[0]));          /* other cores still use what lies on its stack
                                             * 다른 코어들이 아직 이 스택의 내용을 쓴다 */
        CHECK(could_end(kw_thread_self()));
        CHECK(kw_thread_abort(&th[0]) == KW_OK);
        usleep(5000);
        CHECK(kw_thread_join(&th[0], KW_NO_WAIT) == KW_EAGAIN);
        PUT(held_go, 1);
        CHECK(kw_thread_join(&th[0], KW_FOREVER) == KW_OK);
        CHECK(GET(held_arg) == 0x600Du && GET(held_in) == 1u);
        if (way == PREEMPTED)
            CHECK(kw_thread_join(&th[1], KW_FOREVER) == KW_OK);
        start(2, held_caller, KW_CORE(2));  /* held_go is 1: it only has to come through
                                             * held_go가 1이므로 통과하기만 하면 된다 */
        CHECK(kw_thread_join(&th[2], KW_FOREVER) == KW_OK);
        CHECK(GET(held_in) == 99u);
    }
    for (i = 0; i < 200u; i++) {            /* the abort meets the way into the call, too
                                             * 호출 진입 경로에서도 중단을 시도한다 */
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

/* ---- masking ------------------------------------------------------------
 * 마스킹 */
/* Two host threads raise interrupts on the core of the runner. No handler may run while the runner has them masked, and
 * never two at once.
 * 호스트 스레드 두 개가 테스트 실행 코어에 인터럽트를 발생시킨다. 실행 스레드가 마스킹한 동안에는 핸들러가 실행되면 안 되며
 * 둘이 동시에 실행돼서도 안 된다. */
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
        usleep(50);                 /* waiting handlers and the thread get the core in no order: leave it a gap
                                     * 대기 중인 핸들러와 스레드가 코어를 얻는 순서가 정해져 있지 않아 틈을 둔다 */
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
        CHECK(GET(in_isr) == 0);                    /* the mask waited for the one that ran
                                                     * 마스킹할 때 실행 중이던 핸들러를 기다렸다 */
        usleep(300);
        CHECK(GET(isr_runs) == before && GET(in_isr) == 0);
        kw_irq_unlock(key);
        usleep(100);
    }
    for (i = 0; i < 2000 && GET(isr_runs) <= 10u; i++)      /* unmasked: they do run / 마스킹을 풀면 실제로 실행된다 */
        usleep(1000);
    PUT(inject, 0);
    for (i = 0; i < 2; i++)
        (void)pthread_join(p[i], NULL);
    CHECK(!overlap);
    CHECK(isr_runs > 10u);
    stay(KW_AFFINITY_ANY);
}

/* ---- interrupt lines ----------------------------------------------------
 * 인터럽트 라인 */
#if KW_CFG_DRIVER_MODEL                 /* the driver core masks and counts a line that no driver serves
                                         * 드라이버가 처리하지 않는 라인은 드라이버 코어가 마스킹하고 횟수를 센다 */
#include <kw/device.h>
#define RUNS() GET(kw_irq_spurious)
#else                                   /* without it the port calls this one, which also looks at the context
                                         * 드라이버 코어가 없으면 포트가 이 함수를 호출한다. 호출 문맥도 확인한다 */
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

/* Delivery number n has been made and its handler, that of line l, has returned.
 * n번째 전달이 끝나 라인 l의 핸들러가 복귀했다. */
static int wait_runs(uint32_t n, uint32_t l)
{
    int i;

    for (i = 0; i < 2000 && RUNS() != n; i++)
        (void)kw_thread_sleep(1);
    kw_arch_irq_sync(l);                        /* the line is masked after the count / 횟수를 센 뒤 라인을 마스킹한다 */
    return RUNS() == n;
}

static void test_lines(void)
{
    uint32_t key, c, n = RUNS(), i, after;

    kw_sim_irq_raise(5);                                    /* disabled: stays latched / 비활성화해도 래치 상태를 유지한다 */
    (void)kw_thread_sleep(5);
    CHECK(RUNS() == n);
    CHECK(kw_arch_irq_enable(5, 1) == KW_OK && wait_runs(++n, 5));
    for (c = 0; c < NCORES; c++) {
        stay(1u << c);
        for (i = 0; i < 50; i++) {
            CHECK(kw_arch_irq_enable(line_of(i), 1) == KW_OK);
            key = kw_spin_lock(&sl);
            if ((i & 2u) != 0u)
                kw_arch_irq_pend(line_of(i));               /* a request of software, or / 소프트웨어 요청 또는 */
            else
                kw_sim_irq_raise(line_of(i));               /* as the model of a device would, masked
                                                             * 장치 모델처럼 마스킹된 상태에서 요청한다 */
            CHECK(c != KW_CFG_IRQ_CORE || RUNS() == n);     /* latched only / 래치만 됐다 */
            kw_spin_unlock(&sl, key);
            CHECK(c != KW_CFG_IRQ_CORE || RUNS() == n + 1u);        /* taken at the unlock, not some time later
                 * 나중으로 미루지 않고 잠금을 풀 때 처리한다 */
            CHECK(wait_runs(++n, line_of(i)));              /* exactly once / 정확히 한 번 */
        }
        for (i = 0; i < 200; i++) {
            CHECK(kw_arch_irq_enable(line_of(i), 1) == KW_OK);
            kw_sim_irq_raise(line_of(i));
            kw_arch_irq_disable(line_of(i));
            kw_arch_irq_sync(line_of(i));
            after = RUNS();
            usleep(20);
            CHECK(RUNS() == after);                         /* no handler runs or starts after the sync
                                                             * 동기화 후 실행 중이거나 새로 시작하는 핸들러는 없다 */
        }
        n = RUNS();                                         /* both lines are off, their latches may be set
                                                             * 두 라인 모두 꺼져 있지만 래치는 설정돼 있을 수 있다 */
        for (i = 0; i < 2; i++) {
            kw_sim_irq_raise(line_of(i));
            CHECK(kw_arch_irq_enable(line_of(i), 1) == KW_OK && wait_runs(++n, line_of(i)));
        }
    }
    /* The thread on the interrupt core makes no kernel call: the line interrupts it all the same, at the next tick.
     * 인터럽트 코어의 스레드가 커널을 전혀 호출하지 않아도 다음 틱에 라인이 스레드를 인터럽트한다. */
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
