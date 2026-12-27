/* What the kernel calls when the options of component diag are on. The component is not linked: its functions are here.
 * diag 구성 요소의 옵션을 켰을 때 커널이 호출하는 함수다. 구성 요소를 링크하지 않고 여기에 함수를 둔다. */
#include <kw/crash.h>
#include <kw/kw_arch.h>
#include <kw/log.h>
#include "kw_test.h"

static uint32_t kicks[NCORES], kicks_idle[NCORES], captures, fatals, hooks, order;
static uint32_t captured_at, hooked_at, fatal_cause, fatal_code;
static const kw_thread_t *fatal_thread;
static const kw_fault_info_t *captured;

void kw_log_kick(void)
{
    uint32_t core = kw_arch_core_id();

    (void)__atomic_add_fetch(kw_arch_in_isr() ? &kicks[core] : &kicks_idle[core], 1, __ATOMIC_RELAXED);
}

static const void *gone;
static uint32_t ngone;

void kw_log_thread_gone(const void *thread)
{
    if (thread == gone)
        ngone++;
}

void kw_crash_capture_fault(const kw_fault_info_t *info)
{
    captured = info;
    captures++;
    captured_at = ++order;
}

void kw_crash_capture(uint32_t cause, uint32_t code, const kw_thread_t *thread, const char *name, uint32_t aux0, uint32_t aux1)
{
    fatals++;
    fatal_cause = cause;
    fatal_code = code;
    fatal_thread = thread;
    CHECK(name == NULL && aux0 != 0 && aux1 == 0);
    kw_arch_irq_restore(0);
    kw_thread_exit();                   /* the hook would stop the core for good / 훅을 실행하면 코어가 영구 정지한다 */
}

int kw_fault_hook(const kw_fault_info_t *info)
{
    CHECK(info == captured);
    hooks++;
    hooked_at = ++order;
    return KW_FAULT_KILL_THREAD;
}

/* The tick and the idle loop of every core hand the log over.
 * 각 코어의 틱과 유휴 루프가 로그를 넘긴다. */
static void test_log_kick(void)
{
    uint32_t i;

    kw_thread_sleep(50);
    for (i = 0; i < NCORES; i++) {
        CHECK(kicks_idle[i] > 0);
        CHECK(kicks[i] > 0 || KW_CFG_TICKLESS);     /* an idle core has no tick there / 그때 유휴 코어에는 틱이 없다 */
    }
}

/* A core that never idles has only its tick.
 * 유휴 상태가 되지 않는 코어에는 틱만 있다. */
static void test_log_kick_busy(void)
{
    uint32_t core, before;
    kw_tick_t until = kw_tick_get() + 30;

    CHECK(kw_thread_migrate(NULL, 0) == KW_OK);
    core = kw_arch_core_id();
    before = __atomic_load_n(&kicks[core], __ATOMIC_RELAXED);
    while (kw_tick_get() < until)
        kw_arch_cpu_relax();
    CHECK(__atomic_load_n(&kicks[core], __ATOMIC_RELAXED) > before);
    CHECK(kw_thread_set_affinity(NULL, KW_AFFINITY_ANY) == KW_OK);
}

/* The log hears of every thread that has ended, once and before a joiner goes on, however it ended.
 * 스레드가 어떻게 끝나든 로그는 모든 스레드의 종료를 한 번씩 통보받는다. join으로 기다리던 스레드가 재개되기 전이다. */
static void ends_itself(void *arg) { (void)arg; }
static void waits(void *arg) { (void)arg; (void)kw_thread_sleep(KW_FOREVER); }

static void test_thread_gone(void)
{
    static uint32_t stack[1024] __attribute__((aligned(16)));
    static kw_thread_t t;
    uint32_t i;

    gone = &t;
    for (i = 0; i < 4u; i++) {
        ngone = 0;
        CHECK(kw_thread_create(&t, "gone", i % 2u != 0u ? waits : ends_itself, NULL, stack, sizeof(stack), 5, KW_AFFINITY_ANY) == KW_OK);
        if (i % 2u != 0u) {
            (void)kw_thread_sleep(i);
            CHECK(ngone == 0 && kw_thread_abort(&t) == KW_OK);
        }
        CHECK(kw_thread_join(&t, 5000) == KW_OK && ngone == 1);
    }
}

static void test_fault_capture(void)
{
    static uint32_t stack[64];
    static kw_thread_t t;
    kw_fault_info_t f;

    memset(&t, 0, sizeof(t));
    memset(&f, 0, sizeof(f));
    t.name = "faulty";
    f.thread = &t;
    f.vector = KW_FAULT_HARD;
    CHECK(kw_fault_handle(&f, 1) == KW_FAULT_HALT);         /* not recoverable: recorded all the same
                                                             * 복구할 수 없어도 기록한다 */
    CHECK(captures == 1 && hooks == 1 && captured == &f && captured_at < hooked_at);
    t.stack_base = stack;
    t.stack_size = sizeof(stack);
    f.from_thread = f.frame_valid = 1;
    f.sp = (uint32_t)(uintptr_t)stack + 200u;
    CHECK(kw_fault_handle(&f, 0) == KW_FAULT_KILL_THREAD && captures == 2 && captured_at < hooked_at);
    CHECK(strcmp(captured->name, "faulty") == 0 && fatals == 0);
}

static void failing(void *arg)
{
    kw_fatal_hook(7, arg);
}

static void test_fatal_capture(void)
{
    static uint32_t stack[512];
    static kw_thread_t t;

    CHECK(kw_thread_create(&t, "failing", failing, &t, stack, sizeof(stack), 12, KW_AFFINITY_ANY) == KW_OK);
    CHECK(kw_thread_join(&t, 2000) == KW_OK);
    CHECK(fatals == 1 && fatal_cause == KW_CRASH_FATAL && fatal_code == 7 && fatal_thread == &t);
}

/* kw_thread_info_nth() against kw_thread_list().
 * kw_thread_info_nth()를 kw_thread_list()와 비교한다. */
static void test_info_nth(void)
{
    static kw_thread_info_t all[16];
    kw_thread_info_t one;
    uint32_t n = kw_thread_list(all, 16), i;

    CHECK(n >= 1 && n < 16);
    for (i = 0; i < n; i++) {
        CHECK(kw_thread_info_nth(i, &one) == KW_OK);
        CHECK(one.thread == all[i].thread && strcmp(one.name, all[i].name) == 0 && one.stack_size == all[i].stack_size);
        CHECK(one.stack_unused <= all[i].stack_unused);     /* it only gets less / 줄어들기만 한다 */
    }
    memset(&one, 0x5A, sizeof(one));
    CHECK(kw_thread_info_nth(n, &one) == KW_ENOENT && kw_thread_info_nth(~0u, &one) == KW_ENOENT);
    CHECK(((const uint8_t *)&one)[0] == 0x5A);
    CHECK(kw_thread_info_nth(0, NULL) == KW_EINVAL);
}

static void test_holds_mutex(void)
{
    static kw_mutex_t a, b;
    const kw_thread_t *me = kw_thread_self();

    kw_mutex_init(&a);
    kw_mutex_init(&b);
    CHECK(!kw_thread_holds_mutex(me));
    CHECK(kw_mutex_lock(&a, KW_FOREVER) == KW_OK && kw_thread_holds_mutex(me));
    CHECK(kw_mutex_lock(&a, KW_FOREVER) == KW_OK && kw_mutex_lock(&b, KW_FOREVER) == KW_OK);
    CHECK(kw_mutex_unlock(&a) == KW_OK && kw_mutex_unlock(&b) == KW_OK && kw_thread_holds_mutex(me));
    CHECK(kw_mutex_unlock(&a) == KW_OK && !kw_thread_holds_mutex(me));
}

KW_TESTS_BEGIN
    KW_TEST(test_log_kick)
    KW_TEST(test_log_kick_busy)
    KW_TEST(test_thread_gone)
    KW_TEST(test_fault_capture)
    KW_TEST(test_fatal_capture)
    KW_TEST(test_info_nth)
    KW_TEST(test_holds_mutex)
KW_TESTS_END
