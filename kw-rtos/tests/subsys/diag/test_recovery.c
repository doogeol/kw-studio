/* Recovery: what follows a crash, for every cause, policy, state of the thread and level, with the real crash record. A reset
 * and a core that stops come back to the test. The loader is a stand-in; tests/subsys/module/test_module.c has the real one.
 * 실제 크래시 기록으로 원인, 정책, 스레드 상태, 수준별 크래시 후 복구 동작을 검사한다. 리셋하거나 코어가 정지하면 테스트로
 * 돌아온다. 여기서는 로더를 대체하고 tests/subsys/module/test_module.c에서 실제 로더를 사용한다. */
#include <pthread.h>
#include <setjmp.h>
#include <unistd.h>
#include <kw/kw_arch.h>
enum { WENT_ON, RESET_HARD, RESET_SYNCED, STOPPED };
static __attribute__((noreturn)) void leave(int how);
static void stopped(void) { leave(STOPPED); }
#include <kw/drv_os.h>
#include <kw/kw_work.h>
#include "crash_env.h"
#define kw_arch_cpu_relax stopped
#ifndef KW_TEST_RECOVERY_SOURCE                /* the negative control brings one with a defect
                                                * 음성 대조군은 결함이 있는 구현을 제공한다 */
#define KW_TEST_RECOVERY_SOURCE "../../../subsys/diag/kw_recovery.c"
#endif
#include KW_TEST_RECOVERY_SOURCE
#undef kw_arch_cpu_relax
#include "../../../kernel/kw_internal.h"

extern struct kw_recovery_rule *const policy;       /* crash_policy.c: kw_recovery_rules / crash_policy.c의 kw_recovery_rules */

/* ---- the end of a run --------------------------------------------------------------------------------------
 * 실행 종료 */
static jmp_buf back;
static kw_thread_t *test_thread;
static kw_sem_t worker_left;
static volatile int worker_end;
static int masked;                                  /* interrupts were masked at the end / 종료 시 인터럽트가 마스킹돼 있었다 */
static volatile int second_end;                     /* how core 1 ended, and what it left in RAM: test_second_core()
                                                     * 코어 1의 종료 방식과 RAM에 남긴 내용은 test_second_core() 참조 */
static volatile uint32_t second_record;

static void leave(int how)
{
    if (env_core == 2u) {                           /* a host thread, which stands for core 1
                                                     * 코어 1 역할을 하는 호스트 스레드 */
        second_record = kw_crash_get(NULL) != NULL ? kw_crash_get(NULL)->action : 0x100u;
        second_end = how;
        pthread_exit(NULL);
    }
    masked = kw_arch_irq_save() != 0u;
    kw_arch_irq_restore(0);
    if (kw_thread_self() == test_thread)
        longjmp(back, how);
    worker_end = how;                               /* the system work queue / 시스템 작업 큐 */
    (void)kw_sem_give(&worker_left);
    for (;;)
        kw_thread_exit();
}

void kw_arch_reset(void) { leave(RESET_HARD); }
void kw_boot_reset(void) { leave(RESET_SYNCED); }
/* How the code that follows ends.
 * 뒤따르는 코드가 끝나는 방식. */
#define ENDS() setjmp(back)

/* ---- the loader ---------------------------------------------------------------------------------------------
 * 로더 */
#define MOD_A ((const void *)0x20008000u)
#define MOD_B ((const void *)0x2000A000u)
#define IN_FIRMWARE 0x20001000u
static uint32_t base_calls, pin_calls, unloads;
static int pin_result, unload_result;
static const void *unloaded, *thread_of;            /* thread_of: the module of every thread
                                                     * thread_of는 각 스레드가 속한 모듈이다 */

const void *kw_mod_base(const void *addr)
{
    uint32_t a = (uint32_t)(uintptr_t)addr & 0xFFFFE000u;

    base_calls++;
    return a == 0x20008000u ? MOD_A : a == 0x2000A000u ? MOD_B : NULL;
}
const void *kw_mod_thread_base(const kw_thread_t *t) { CHECK(t != NULL); return thread_of; }
int kw_mod_ref(const void *addr, int delta)
{
    CHECK(delta == 1 && (addr == MOD_A || addr == MOD_B));
    pin_calls++;
    return pin_result;
}
int kw_mod_unload_base(const void *base)
{
    unloads++;
    unloaded = base;
    return unload_result;
}

/* ---- helpers -------------------------------------------------------------------------------------------------
 * 보조 함수 */
static kw_thread_t thread = { .name = "victim" };

static void set_policy(uint8_t cause, uint8_t action, uint8_t other)
{
    policy[0] = (struct kw_recovery_rule){ cause, action };
    policy[1] = (struct kw_recovery_rule){ 0, other };
}

/* A new run whose ledger says that `abnormal` starts went wrong before it.
 * 이전 시동 중 `abnormal`번 실패했다고 기록된 상태에서 새로 실행한다. */
static uint32_t run_after(uint32_t abnormal)
{
    test_thread = kw_thread_self();
    env_power_on(0);
    ledger_set(abnormal, 1, 0);
    env_reset(KW_BOOT_RESET_SOFTWARE);
    ready = level = 0;
    base_calls = pin_calls = unloads = 0;
    pin_result = unload_result = KW_OK;
    unloaded = thread_of = NULL;
    memset(&thread, 0, sizeof(thread));
    thread.name = "victim";
    return kw_diag_init();
}

static uint32_t noted(void)
{
    const struct kw_crash_head *h = kw_crash_get(NULL);

    return h != NULL ? h->action : 0x100u;
}

/* What the fault handler of the port does.
 * 포트의 폴트 핸들러가 하는 일. */
static int fault(const kw_fault_info_t *f, int *result)
{
    int how = ENDS();

    if (how == WENT_ON) {
        kw_crash_capture_fault(f);
        *result = kw_fault_hook(f);
    }
    return how;
}

/* ---- the table of actions -------------------------------------------------------------------------------------
 * 조치 표 */
enum { H = KW_RECOVER_HALT, K = KW_RECOVER_KILL, U = KW_RECOVER_UNLOAD, R = KW_RECOVER_RESET };
static const struct state {
    const char *what;
    uint32_t pc;
    uint8_t recoverable, frame, mutex, own, pinned;     /* pinned: the module can be pinned
                                                         * pinned는 모듈을 고정할 수 있음을 나타낸다 */
    uint8_t cause, kill, unload;                        /* cause of the record; what KILL and UNLOAD of the policy become
                                                         * 기록의 원인과 정책의 KILL 및 UNLOAD가 실제로 취하는 조치 */
} states[] = {
    { "handler or kernel",              IN_FIRMWARE, 0, 1, 0, 0, 1, KW_CRASH_FAULT_FATAL,  R, R },
    { "module code in a handler",       0x20008100u, 0, 1, 0, 1, 1, KW_CRASH_FAULT_FATAL,  R, R },
    { "no room for the registers",      IN_FIRMWARE, 1, 0, 0, 0, 1, KW_CRASH_FAULT_FATAL,  R, R },
    { "firmware",                       IN_FIRMWARE, 1, 1, 0, 0, 1, KW_CRASH_FAULT,        K, K },
    { "firmware, holds a mutex",        IN_FIRMWARE, 1, 1, 1, 0, 1, KW_CRASH_FAULT,        R, R },
    { "firmware code, module's thread", IN_FIRMWARE, 1, 1, 0, 1, 1, KW_CRASH_FAULT,        K, K },
    { "module",                         0x20008100u, 1, 1, 0, 1, 1, KW_CRASH_FAULT_MODULE, K, U },
    { "module, holds a mutex",          0x20008100u, 1, 1, 1, 1, 1, KW_CRASH_FAULT_MODULE, R, R },
    { "module code, firmware's thread", 0x20008100u, 1, 1, 0, 0, 1, KW_CRASH_FAULT_MODULE, R, R },
    { "module that is going",           0x20008100u, 1, 1, 0, 1, 0, KW_CRASH_FAULT_MODULE, K, R },
};

static void test_faults(void)
{
    uint32_t i, a, level_of, wrong = 0;

    for (i = 0; i < sizeof(states) / sizeof(states[0]); i++) {
        const struct state *s = &states[i];

        for (level_of = 0; level_of < 3; level_of++) {
            for (a = 0; a < 8; a++) {               /* the action, in an entry of its own or as the default
                                                     * 별도 항목이나 기본값으로 지정한 조치 */
                static const uint8_t before[] = { 0, KW_CFG_RECOVERY_SAFE_AFTER, KW_CFG_RECOVERY_HALT_AFTER };
                kw_fault_info_t f;
                uint32_t want = (a & 3u) == U ? s->unload : (a & 3u) == K ? s->kill : a & 3u;
                int how, result = -1, good;

                CHECK(run_after(before[level_of]) == level_of && kw_recovery_level() == level_of);
                set_policy(a < 4 ? s->cause : KW_CRASH_PANIC, a < 4 ? (uint8_t)a : H + 1u, a < 4 ? (s->cause == 1 ? H : K) : (uint8_t)(a - 4u));
                f = env_fault(&thread, s->pc, 0);
                f.recoverable = s->recoverable;
                f.frame_valid = s->frame;
                if (s->mutex)
                    thread.mutexes = 1;
                thread_of = s->own ? MOD_A : NULL;
                pin_result = s->pinned ? KW_OK : KW_EBUSY;
                if (want == R && level_of == KW_RECOVERY_LAST)
                    want = H;
                how = fault(&f, &result);
                good = noted() == want && kw_crash_get(NULL)->cause == s->cause &&
                       (want == R ? how == RESET_HARD && result == -1 :
                                    how == WENT_ON && result == (want == H ? KW_FAULT_HALT : KW_FAULT_KILL_THREAD)) &&
                       (s->recoverable && s->frame ? base_calls == 2u : base_calls == 0u) &&
                       kw_crash_resets() == before[level_of] + (want == K || want == U ? 0u : 1u);
                if (want == U) {
                    CHECK(kw_workq_flush(&kw_sys_workq, 2000) == KW_OK);
                    good = good && unloads == 1 && unloaded == MOD_A && pin_calls == 1 && victim == NULL;
                }
                if (!good) {
                    printf("  %s, policy %u, level %u: action %u, not %u; end %d, result %d\n", s->what, a, level_of, noted(), want, how, result);
                    wrong++;
                }
            }
        }
    }
    CHECK(wrong == 0);
}

/* Everything else that ends a run: KILL and UNLOAD make no sense there.
 * 실행을 끝내는 나머지 모든 경우에는 KILL과 UNLOAD가 의미 없다. */
static void test_other_causes(void)
{
    static const uint8_t causes[] = { KW_CRASH_FATAL, KW_CRASH_SUPERVISION, KW_CRASH_PANIC };
    uint32_t i, a, last;

    for (i = 0; i < 3; i++) {
        for (last = 0; last < 2; last++) {
            for (a = 0; a < 4; a++) {
                uint32_t want = a == H || last ? H : R;
                int how;

                (void)run_after(last ? KW_CFG_RECOVERY_HALT_AFTER : 0);
                set_policy(causes[i], (uint8_t)a, a == H ? R : H);
                how = ENDS();
                if (how == WENT_ON) {
                    if (causes[i] == KW_CRASH_FATAL)
                        kw_fatal_hook(1, &thread);
                    else if (causes[i] == KW_CRASH_PANIC)
                        kw_recovery_panic("reason", 77);
                    kw_crash_capture(KW_CRASH_SUPERVISION, 2, NULL, "client", 0, 0);
                    kw_recovery_act(KW_CRASH_SUPERVISION);
                }
                CHECK(how == (want == H ? STOPPED : causes[i] == KW_CRASH_PANIC ? (KW_CFG_BOOT ? RESET_SYNCED : RESET_HARD) : RESET_HARD));
                CHECK(noted() == want && kw_crash_get(NULL)->cause == causes[i]);
                /* Neither another thread nor a handler runs from the decision on; before kw_boot_reset() both have to.
                 * 판정 이후에는 다른 스레드와 핸들러가 모두 실행되지 않는다. kw_boot_reset() 전에는 둘 다 실행되어야 한다. */
                CHECK(how == RESET_SYNCED || masked);
            }
        }
    }
    CHECK(kw_crash_get(NULL) != NULL && strcmp(kw_crash_get(NULL)->name, "reason") == 0 && kw_crash_get(NULL)->aux[0] == 77);
    CHECK(base_calls == 0 && kw_crash_get(NULL)->aux[1] != 0);
}

/* A panic where nobody may block: from a handler or with interrupts masked. No call that syncs storage.
 * 핸들러 안이거나 인터럽트가 마스킹돼 블로킹할 수 없을 때의 패닉이다. 저장 장치를 동기화하는 호출이 없다. */
static void test_panic_masked(void)
{
    int how;

    (void)run_after(0);
    set_policy(KW_CRASH_FAULT, H, R);
    how = ENDS();
    if (how == WENT_ON) {
        (void)kw_arch_irq_save();
        kw_recovery_panic("masked", 1);
    }
    CHECK(how == RESET_HARD && masked && noted() == R);
}

#if KW_CFG_NUM_CORES > 1
static volatile int second_gave_way;                /* it is not the one that writes / 기록을 쓰는 쪽이 아니다 */

/* Core 1 faults while core 0 writes its record, and has nothing to write: it may not reset before that record is whole.
 * 코어 0이 기록을 쓰는 동안 코어 1에 폴트가 발생한다. 코어 1은 쓸 것이 없으며 기록이 완성되기 전에 리셋하면 안 된다. */
static void *second_core(void *arg)
{
    kw_fault_info_t f = env_fault(&thread, IN_FIRMWARE + 0x100u, 0);

    (void)arg;
    env_core = 2;
    kw_crash_capture_fault(&f);
    second_gave_way = verdict[1] == LOST;
    (void)kw_fault_hook(&f);
    second_end = WENT_ON;
    return NULL;
}

static pthread_t second;
static void start_second_core(void)
{
    uint32_t i;

    CHECK(pthread_create(&second, NULL, second_core, NULL) == 0);
    for (i = 0; i < 5000u && !second_gave_way; i++)
        (void)usleep(1000);
    CHECK(second_gave_way);
    (void)usleep(2000);                             /* it would have reset long ago / 이미 한참 전에 리셋됐을 것이다 */
    CHECK(second_end == -1);
}

static void test_second_core(void)
{
    kw_fault_info_t f = env_fault(&thread, IN_FIRMWARE, KW_DT_DATA_RAM_BASE);
    int how, result = -1;

    (void)run_after(0);
    set_policy(KW_CRASH_PANIC, H, R);
    second_end = -1;
    second_gave_way = 0;
    env_core = 1;
    env_ram_fault = start_second_core;
    how = fault(&f, &result);
    env_core = 0;
    CHECK(pthread_join(second, NULL) == 0);
    CHECK(how == RESET_HARD && second_end == RESET_HARD && second_record == R);
    CHECK(noted() == R && kw_crash_get(NULL)->core == 0 && kw_crash_get(NULL)->cause == KW_CRASH_FAULT);
    /* A core that died in the middle of its record does not keep the others from the reset.
     * 기록을 쓰다 멈춘 코어가 있어도 다른 코어는 리셋할 수 있다. */
    (void)run_after(0);
    writing[1] = 1;
    CHECK(fault(&f, &result) == RESET_HARD && noted() == R);
}
#endif

/* ---- fatal errors ------------------------------------------------------------------------------------------------
 * 치명적 오류 */
static void test_fatal_with_lock(void)
{
    kw_key_t key;
    int how;

    (void)run_after(0);
    set_policy(KW_CRASH_PANIC, H, R);
    key = kw_lock();                                /* no call that waits for the kernel, and none that syncs storage
                                                     * 커널을 기다리거나 저장 장치를 동기화하는 호출이 없다 */
    how = ENDS();
    if (how == WENT_ON)
        kw_fatal_hook(2, NULL);
    kw_unlock(key);
    CHECK(how == RESET_HARD && noted() == R && kw_crash_get(NULL)->code == 2);
}

static void test_halt_stays(void)
{
    kw_fault_info_t f = env_fault(&thread, IN_FIRMWARE, 0);
    int how, result = -1, code;

    for (code = 1; code <= 3; code++) {
        (void)run_after(0);
        set_policy(KW_CRASH_PANIC, R, H);
        how = ENDS();
        if (how == WENT_ON)
            kw_fatal_hook(code, &thread);
        CHECK(how == STOPPED && noted() == H && kw_crash_get(NULL)->code == code);
    }
    /* A fault with HALT: the port then calls the hook of fatal errors with code 4, which changes nothing.
     * HALT를 적용한 폴트다. 이어서 포트가 코드 4로 치명적 오류 훅을 호출해도 바뀌는 것은 없다. */
    (void)run_after(0);
    CHECK(fault(&f, &result) == WENT_ON && result == KW_FAULT_HALT);
    set_policy(KW_CRASH_PANIC, R, R);
    how = ENDS();
    if (how == WENT_ON)
        kw_fatal_hook(4, &thread);
    CHECK(how == STOPPED && noted() == H && kw_crash_get(NULL)->cause == KW_CRASH_FAULT && kw_crash_resets() == 1);
}

/* A fault while the panic of this core is on its way to the reset, for example in a driver that syncs.
 * 이 코어에서 패닉 후 리셋으로 넘어가던 중에 발생한 폴트다. 동기화 중인 드라이버에서도 발생할 수 있다. */
static void test_fault_after_panic(void)
{
    kw_fault_info_t f = env_fault(&thread, IN_FIRMWARE, 0);
    int how, result = -1;

    (void)run_after(0);
    set_policy(KW_CRASH_FAULT, K, R);
    how = ENDS();
    if (how == WENT_ON)
        kw_recovery_panic("first", 1);
    CHECK(how != WENT_ON && noted() == R);
    CHECK(fault(&f, &result) == WENT_ON && result == KW_FAULT_KILL_THREAD);
    CHECK(noted() == R && kw_crash_get(NULL)->cause == KW_CRASH_PANIC && kw_crash_resets() == 1);
}

/* ---- the level ---------------------------------------------------------------------------------------------------
 * 수준 */
static void test_escalation(void)
{
    uint32_t i, lvl;
    int how;

    set_policy(KW_CRASH_PANIC, R, R);
    env_power_on(0xFF);
    for (i = 0; i < 7; i++) {                       /* a wrong clock: every start ends before kw_diag_init()
                                                     * 잘못된 클록으로 매번 kw_diag_init() 전에 시동이 끝난다 */
        ready = level = 0;
        how = ENDS();
        if (how == WENT_ON)
            kw_fatal_hook(5, NULL);
        CHECK(kw_crash_resets() == i + 1u && kw_crash_get(NULL)->code == 5 && kw_crash_get(NULL)->resets == i);
        CHECK(how == (i < KW_CFG_RECOVERY_HALT_AFTER ? RESET_HARD : STOPPED) && noted() == (i < KW_CFG_RECOVERY_HALT_AFTER ? R : H));
        env_reset(KW_BOOT_RESET_SOFTWARE);
    }
    /* The hardware watchdog resets, and nobody writes a record.
     * 하드웨어 워치독이 리셋하고 아무도 기록을 쓰지 않는다. */
    env_power_on(0);
    for (i = 0; i <= 7; i++) {
        lvl = i < KW_CFG_RECOVERY_SAFE_AFTER ? KW_RECOVERY_NORMAL : i < KW_CFG_RECOVERY_HALT_AFTER ? KW_RECOVERY_SAFE : KW_RECOVERY_LAST;
        ready = level = 0;
        CHECK(kw_diag_init() == lvl && kw_crash_resets() == i && kw_crash_get(NULL) == NULL);
        env_reset(KW_BOOT_RESET_WATCHDOG);
    }
    /* The level belongs to the start: a run that turns out well says so for the next one.
     * 수준은 시동 시 정해진다. 실행이 정상이라면 다음 시동을 위해 이를 알린다. */
    ready = 0;
    CHECK(kw_diag_init() == KW_RECOVERY_LAST);
    kw_crash_healthy();
    CHECK(kw_recovery_level() == KW_RECOVERY_LAST);
    env_reset(KW_BOOT_RESET_SOFTWARE);
    ready = 0;
    CHECK(kw_diag_init() == KW_RECOVERY_NORMAL);
}

/* An application, or the loader, ends the run and has written no record.
 * 애플리케이션이나 로더가 기록을 남기지 않고 실행을 끝낸다. */
static void test_act_without_record(void)
{
    kw_fault_info_t f = env_fault(&thread, IN_FIRMWARE, 0);
    uint32_t with_init, i, lvl;
    int how, result = -1;

    for (with_init = 0; with_init < 2; with_init++) {
        set_policy(KW_CRASH_PANIC, R, R);
        env_power_on(0xFF);
        for (i = 0; i < 7; i++) {
            lvl = i < KW_CFG_RECOVERY_SAFE_AFTER ? KW_RECOVERY_NORMAL : i < KW_CFG_RECOVERY_HALT_AFTER ? KW_RECOVERY_SAFE : KW_RECOVERY_LAST;
            ready = level = 0;
            CHECK(!with_init || kw_diag_init() == lvl);
            how = ENDS();
            if (how == WENT_ON)
                kw_recovery_act(KW_CRASH_SUPERVISION);
            CHECK(kw_crash_resets() == i + 1u && kw_crash_get(NULL) == NULL);
            CHECK(how == (i < KW_CFG_RECOVERY_HALT_AFTER ? RESET_HARD : STOPPED) && masked);
            env_reset(KW_BOOT_RESET_SOFTWARE);
        }
    }

    /* The record of a module's crash is cleared, and then the unload fails.
     * 모듈의 크래시 기록을 지운 뒤 언로드가 실패한다. */
    (void)run_after(0);
    set_policy(KW_CRASH_PANIC, R, K);
    CHECK(fault(&f, &result) == WENT_ON && result == KW_FAULT_KILL_THREAD && kw_crash_resets() == 0);
    CHECK(kw_crash_clear() == KW_OK);
    set_policy(KW_CRASH_PANIC, R, R);
    victim = MOD_A;
    unload_result = KW_EBUSY;
    how = ENDS();
    if (how == WENT_ON)
        unload_victim(&unload_work);
    victim = NULL;
    CHECK(how == RESET_HARD && unloads == 1 && kw_crash_get(NULL) == NULL && kw_crash_resets() == 1);
}

/* ---- unload in the work queue ----------------------------------------------------------------------------------------
 * 작업 큐에서 언로드 */
static kw_sem_t gate;
static void hold(kw_work_t *w) { (void)w; (void)kw_sem_take(&gate, KW_FOREVER); }

static void test_second_victim(void)
{
    static kw_work_t blocker;
    kw_fault_info_t a = env_fault(&thread, 0x20008100u, 0), b = env_fault(&thread, 0x2000A100u, 0);
    int result = -1;

    (void)run_after(0);
    set_policy(KW_CRASH_FAULT_MODULE, U, R);
    kw_sem_init(&gate, 0, 1);
    kw_work_init(&blocker, hold);
    (void)kw_work_submit(&kw_sys_workq, &blocker);
    thread_of = MOD_A;
    CHECK(fault(&a, &result) == WENT_ON && result == KW_FAULT_KILL_THREAD && unloads == 0 && victim == MOD_A);
    thread_of = MOD_B;
    CHECK(fault(&b, &result) == RESET_HARD && noted() == R && pin_calls == 1 && victim == MOD_A);
    CHECK((kw_crash_get(NULL)->flags & KW_CRASH_F_LATER) != 0u);
    (void)kw_sem_give(&gate);
    CHECK(kw_workq_flush(&kw_sys_workq, 2000) == KW_OK && unloads == 1 && unloaded == MOD_A && victim == NULL);
}

/* Last: the worker of the queue does not come back.
 * 큐의 작업 스레드가 복귀하지 않으므로 마지막에 실행한다. */
static void test_unload_fails(void)
{
    kw_fault_info_t f = env_fault(&thread, 0x20008100u, 0);
    int result = -1;

    (void)run_after(0);
    set_policy(KW_CRASH_FAULT_MODULE, U, R);
    kw_sem_init(&worker_left, 0, 1);
    thread_of = MOD_A;
    unload_result = KW_EBUSY;
    CHECK(fault(&f, &result) == WENT_ON && result == KW_FAULT_KILL_THREAD);
    CHECK(kw_sem_take(&worker_left, 5000) == KW_OK && worker_end == RESET_HARD);
    CHECK(noted() == R && kw_crash_get(NULL)->cause == KW_CRASH_FAULT_MODULE && kw_crash_resets() == 1);
}

void kw_test_area_init(void)
{
    /* Between the crash and its action the core stays the same, as in a handler.
     * 핸들러에서처럼 크래시부터 조치까지 코어가 바뀌지 않는다. */
    CHECK(kw_sys_workq_start() == KW_OK && kw_thread_set_affinity(NULL, 1u) == KW_OK);
}

KW_TESTS_BEGIN
    KW_TEST(test_faults)
    KW_TEST(test_other_causes)
    KW_TEST(test_panic_masked)
#if KW_CFG_NUM_CORES > 1
    KW_TEST(test_second_core)
#endif
    KW_TEST(test_fatal_with_lock)
    KW_TEST(test_halt_stays)
    KW_TEST(test_fault_after_panic)
    KW_TEST(test_escalation)
    KW_TEST(test_act_without_record)
    KW_TEST(test_second_victim)
    KW_TEST(test_unload_fails)
KW_TESTS_END
