/* The whole kernel as machine code, in three stages: (0) threads on every core with a semaphore, a mutex, an atomic word
 * and register contents across preemption, (1) cross-core calls, a work queue, blocking calls with interrupts masked,
 * (2) a device line that is enabled, disabled and synchronised from every core, (3) a thread that is removed after a CPU
 * fault. Exit code 0 = all right; every check has a code of its own. Runners: run_kernel.py, run_checks.py.
 * 전체 커널 기계어를 세 단계로 시험한다. (0) 모든 코어에서 스레드를 실행해 세마포어, mutex, 원자 워드, 선점 전후의 레지스터
 * 내용을 확인한다. (1) 코어 간 호출, 작업 큐, 인터럽트가 마스킹된 상태의 블로킹 호출을 확인한다. (2) 각 코어에서 장치 라인을
 * 활성화, 비활성화하고 동기화한다. (3) CPU 폴트 후 스레드를 제거한다. 정상 종료 코드는 0이며 검사마다 별도 코드가 있다.
 * 실행기는 run_kernel.py와 run_checks.py다. */
#include "test_image.h"
#include <kw/kw_fault.h>
#include <kw/kw_work.h>

#define N KW_CFG_NUM_CORES
#define ROUNDS 40u

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t started, stage, lines_seen;

static volatile uint32_t cnt_a, cnt_b, shared, spin_done[N], spin_core_bad, line_core_bad, faults, reg_fail;
static kw_atomic_t atom, reg_done, called;
static kw_sem_t sem;
static kw_mutex_t mtx;
static kw_thread_t ta, tb, tc, spin[N], treg[2], tbad;
#define SMALL (KW_ARCH_STACK_MIN_WORDS + 24u > 96u ? KW_ARCH_STACK_MIN_WORDS + 24u : 96u)      /* words of a stack
     * 스택의 워드 수 */
static uint32_t sa[SMALL] TEST_STACK, sb[SMALL] TEST_STACK, sc[256] TEST_STACK, sspin[N][SMALL] TEST_STACK, sreg[2][SMALL] TEST_STACK;
static uint32_t sbad[SMALL] TEST_STACK;
static kw_workq_t wq;
static uint32_t swq[SMALL + 32u] TEST_STACK;

FATAL_ENDS_THE_RUN

static void taker(void *arg)
{
    (void)arg;
    while (cnt_a < ROUNDS) {
        if (kw_sem_take(&sem, KW_FOREVER) != KW_OK)
            finish(0xE001);
        cnt_a++;
    }
}

static void giver(void *arg)
{
    (void)arg;
    while (cnt_b < ROUNDS) {
        (void)kw_sem_give(&sem);
        cnt_b++;
        (void)kw_thread_sleep(1);
    }
}

static void spinner(void *arg)          /* one per core, pinned: all of them contend for one mutex
                                         * 코어마다 하나씩 고정하며 모두 mutex 하나를 두고 경합한다 */
{
    uint32_t core = (uint32_t)(uintptr_t)arg, i;

    for (i = 0; i < ROUNDS; i++) {
        (void)kw_mutex_lock(&mtx, KW_FOREVER);
        if (kw_core_id() != core)
            spin_core_bad++;
        shared = shared + 1;
        (void)kw_mutex_unlock(&mtx);
        (void)kw_atomic_inc(&atom);
        if ((i & 7u) == 0)
            kw_thread_yield();
    }
    spin_done[core] = 1;
}

/* Fills r4-r11 with numbers that follow from `pattern`, turns `loops` times without a kernel call and returns 0 if all
 * eight still hold them. Two threads of one core run it, so only SysTick switches between them, every tick (the images
 * have a time slice of one tick).
 * `pattern`으로 정한 값을 r4~r11에 채우고 커널 호출 없이 `loops`번 돈 뒤 8개가 모두 그대로면 0을 반환한다. 같은 코어에서
 * 스레드 두 개가 실행하므로 매 틱마다 SysTick만 이 둘을 전환한다. 이미지의 시간 할당량은 한 틱이다. */
__attribute__((naked, noinline)) static uint32_t reg_spin(uint32_t pattern, uint32_t loops)
{
    (void)pattern;
    (void)loops;
    __asm volatile(
        ".syntax unified\n"
        "    push {r4-r7, lr}\n"
        "    mov  r2, r8\n    mov  r3, r9\n    mov  r4, r10\n    mov  r5, r11\n"
        "    push {r2-r5}\n"
        "    adds r4, r0, #4\n    adds r5, r0, #5\n    adds r6, r0, #6\n    adds r7, r0, #7\n"
        "    adds r2, r0, #1\n    mov  r8, r2\n    adds r2, r2, #1\n    mov  r9, r2\n"
        "    adds r2, r2, #1\n    mov  r10, r2\n    adds r2, r2, #1\n    mov  r11, r2\n"
        "1:  subs r1, r1, #1\n    bne  1b\n"
        "    subs r4, r4, #4\n    cmp  r4, r0\n    bne  9f\n"
        "    subs r5, r5, #5\n    cmp  r5, r0\n    bne  9f\n"
        "    subs r6, r6, #6\n    cmp  r6, r0\n    bne  9f\n"
        "    subs r7, r7, #7\n    cmp  r7, r0\n    bne  9f\n"
        "    mov  r2, r8\n    subs r2, r2, #1\n    cmp  r2, r0\n    bne  9f\n"
        "    mov  r2, r9\n    subs r2, r2, #2\n    cmp  r2, r0\n    bne  9f\n"
        "    mov  r2, r10\n    subs r2, r2, #3\n    cmp  r2, r0\n    bne  9f\n"
        "    mov  r2, r11\n    subs r2, r2, #4\n    cmp  r2, r0\n    bne  9f\n"
        "    movs r0, #0\n    b    8f\n"
        "9:  movs r0, #1\n"
        "8:  pop  {r2-r5}\n"
        "    mov  r8, r2\n    mov  r9, r3\n    mov  r10, r4\n    mov  r11, r5\n"
        "    pop  {r4-r7, pc}\n"
        ".syntax divided\n");
}

static void regs(void *arg)
{
    if (reg_spin(0x1000u * (1u + (uint32_t)(uintptr_t)arg), 12000u))
        reg_fail++;
    (void)kw_atomic_inc(&reg_done);
}

int kw_fault_hook(const kw_fault_info_t *f)
{
    faults++;
    return f->recoverable && f->frame_valid ? KW_FAULT_KILL_THREAD : KW_FAULT_HALT;
}

static void bad_thread(void *arg)
{
    (void)arg;
    TEST_CRASH();
    finish(0xE010);
}

/* Whoever takes the line masks and counts it: the driver core, or the handler here.
 * 드라이버 코어나 여기의 핸들러 중 라인을 처리하는 쪽이 마스킹하고 횟수를 센다. */
#if KW_CFG_DRIVER_MODEL
#include <kw/device.h>
static uint32_t line_runs(void) { return *(volatile uint32_t *)&kw_irq_spurious; }
#else
static volatile uint32_t runs;
static uint32_t line_runs(void) { return runs; }
void kw_irq_dispatch(uint32_t line)
{
#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1
    uint32_t owner = kw_board_irq_core(TEST_LINE);
#else
    uint32_t owner = KW_CFG_IRQ_CORE;
#endif

    if (kw_arch_core_id() != owner || !kw_arch_in_isr() || line != TEST_LINE)
        line_core_bad++;
    kw_arch_irq_disable(line);
    runs++;
}
#endif

static void on_core(void *arg)
{
    (void)arg;
    if (KW_ARCH_KEY_UNMASKED(kw_arch_irq_save()))           /* a handler of a device could come in between
                                                             * 장치 핸들러가 사이에 끼어들 수 있다 */
        finish(0xE015);
    (void)kw_atomic_or(&called, 1u << kw_arch_core_id());
}

struct job { kw_work_t w; kw_sem_t done; uint32_t *hit; };

static void job_fn(kw_work_t *w)
{
    struct job *j = (struct job *)w;

    (*j->hit)++;
    (void)kw_sem_give(&j->done);
}

static void check_threads(void)
{
    uint32_t c, ok;

    for (;;) {
        ok = cnt_a >= ROUNDS && cnt_b >= ROUNDS && kw_atomic_get(&reg_done) == 2u;
        for (c = 0; c < N; c++)
            ok = ok && (spin_done[c] || !(started & (1u << c)));
        if (ok)
            break;
        (void)kw_thread_sleep(2);
    }
    if (kw_thread_join(&ta, KW_FOREVER) != KW_OK || kw_thread_join(&tb, KW_FOREVER) != KW_OK)
        finish(0xE002);
    for (c = 0, ok = 0; c < N; c++)
        ok += (started >> c) & 1u;
    if (shared != ROUNDS * ok || atom != ROUNDS * ok || spin_core_bad || cnt_a != ROUNDS || reg_fail)
        finish(0xE003);
    if (kw_cores_online() != started)
        finish(0xE004);
}

static void check_calls(void)
{
    uint32_t c, i, hits = 0;
    kw_key_t key;

    if (kw_smp_call(0xFFFFFFFFu, on_core, NULL) != KW_OK || called != started)
        finish(0xE005);
    if (kw_smp_call(~started, on_core, NULL) != KW_EINVAL)      /* only cores that are not there / 존재하지 않는 코어들만 */
        finish(0xE006);
    /* Completion objects on the stack, the worker on another core: nobody touches them after the wait.
     * 완료 객체는 스택에 있고 작업 스레드는 다른 코어에 있다. 대기가 끝나면 아무도 객체를 건드리지 않는다. */
    if (kw_workq_start(&wq, "wq", swq, sizeof(swq), 4, KW_AFFINITY_ANY) != KW_OK)
        finish(0xE007);
    for (i = 0; i < 20; i++) {
        struct job j;

        kw_work_init(&j.w, job_fn);
        kw_sem_init(&j.done, 0, 1);
        j.hit = &hits;
        (void)kw_work_submit(&wq, &j.w);
        if (kw_sem_take(&j.done, KW_FOREVER) != KW_OK)
            finish(0xE008);
        for (c = 0; c < sizeof(j) / 4u; c++)
            ((volatile word_t *)(void *)&j)[c] = 0xDEADBEEFu;
    }
    if (hits != 20u || kw_workq_flush(&wq, KW_FOREVER) != KW_OK)
        finish(0xE009);
    key = kw_irq_lock();
    if (kw_sem_take(&sem, 5) != KW_EISR || kw_thread_sleep(5) != KW_EISR || kw_workq_flush(&wq, 5) != KW_EISR)
        finish(0xE00A);
    if (kw_smp_call(0xFFFFFFFFu, on_core, NULL) != KW_EISR)
        finish(0xE016);
    kw_irq_unlock(key);
}

/* In a thread no handler is active, so MSP is at the top: the call chain of the boot code is gone.
 * 스레드에서는 활성 핸들러가 없어 MSP가 맨 위에 있다. 부트 코드의 호출 체인은 사라졌다. */
static int msp_at_top(void)
{
    uint32_t msp, core;
    kw_key_t key = kw_irq_lock();               /* stay on this core / 이 코어에 계속 남는다 */

    __asm volatile("mrs %0, msp" : "=r"(msp));
    core = kw_arch_core_id();
    kw_irq_unlock(key);
    return msp == (uint32_t)(uintptr_t)kw_arch_hstack[core] + KW_CFG_HANDLER_STACK_SIZE;
}

static void check_lines(void)
{
    uint32_t c, i, seen;

    if (!msp_at_top())
        finish(0xE012);

    if (kw_arch_irq_enable(TEST_LINE, KW_DT_IRQ_PRIO_LEVELS) != KW_EINVAL || kw_arch_irq_enable(KW_ARCH_NUM_IRQS, 1) != KW_EINVAL)
        finish(0xE00B);
#if KW_CFG_NUM_CORES > 1
    if (kw_arch_irq_enable(KW_DT_IPI_IRQ, 1) != KW_EINVAL)
        finish(0xE00B);
    /* The inter-processor interrupt must not preempt a device handler: kw_arch_irq_sync() relies on it.
     * 프로세서 간 인터럽트는 장치 핸들러를 선점하면 안 된다. kw_arch_irq_sync()가 이 조건에 의존한다. */
    if (kw_arch_irq_enable(TEST_LINE, KW_DT_IPI_IRQ_PRIO + 1u) != KW_EINVAL)
        finish(0xE013);
#endif
    if (KW_ARCH_NUM_IRQS <= TEST_LINE) {                /* one core, no device in the devicetree: no vector for it
                                                         * 단일 코어이며 devicetree에 장치가 없어 해당 벡터도 없다 */
        if (kw_arch_irq_enable(TEST_LINE, 1) != KW_EINVAL)
            finish(0xE00B);
        return;
    }
    for (c = 0; c < N; c++) {
        if (!(started & (1u << c)))
            continue;
        (void)kw_thread_migrate(NULL, c);
        if (!msp_at_top())
            finish(0xE012);
        for (i = 0; i < 3; i++) {
            seen = line_runs();
            if (kw_arch_irq_enable(TEST_LINE, 1) != KW_OK)
                finish(0xE00C);
#ifdef TEST_SELF_PEND
            /* The QEMU board has no peripheral on this input. Exercise its real NVIC from every CPU.
             * QEMU 보드의 이 입력에는 장치가 없다. 모든 코어에서 해당 NVIC에 직접 요청한다. */
            kw_arch_irq_pend(TEST_LINE);
#endif
            while (line_runs() == seen) { }
            kw_arch_irq_sync(TEST_LINE);
            lines_seen++;
        }
        if (kw_arch_irq_enable(TEST_LINE, 1) != KW_OK)
            finish(0xE00C);
        kw_arch_irq_disable(TEST_LINE);
        kw_arch_irq_sync(TEST_LINE);
        seen = line_runs();
        kw_arch_busy_wait(50);
        if (line_runs() != seen)
            finish(0xE00D);
    }
    if (line_core_bad)
        finish(0xE00E);
}

/* What TEST_CRASH() ends in.
 * TEST_CRASH()가 일으키는 폴트 종류 */
#ifdef __ARM_ARCH_6M__
#define VECTOR KW_FAULT_HARD
#elif defined(TEST_NO_BUS_ERRORS)
#define VECTOR KW_FAULT_USAGE
#else
#define VECTOR KW_FAULT_BUS
#endif

static void check_faults(void)
{
    uint32_t i;

    for (i = 0; i < 3; i++) {
        (void)kw_thread_create(&tbad, "bad", bad_thread, NULL, sbad, sizeof(sbad), 3, KW_AFFINITY_ANY);
        if (kw_thread_join(&tbad, 100) != KW_OK || faults != i + 1u)
            finish(0xE00F);
        if (kw_last_fault.name[0] != 'b' || kw_last_fault.name[3] != 0 || kw_last_fault.vector != VECTOR)
            finish(0xE011);
    }
}

static void checker(void *arg)
{
    (void)arg;
    check_threads();
    stage = 1;
    check_calls();
    stage = 2;
    check_lines();
    stage = 3;
    check_faults();
    finish(0);
}

int main(void)
{
    uint32_t c;

    lines_seen = 0;                             /* the runner reads it also from an image that has no line
                                                 * 실행기는 라인이 없는 이미지에서도 이 값을 읽는다 */
    kw_kernel_init();
    kw_sem_init(&sem, 0, 0);
    kw_mutex_init(&mtx);
    (void)kw_thread_create(&ta, "taker", taker, NULL, sa, sizeof(sa), 5, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tb, "giver", giver, NULL, sb, sizeof(sb), 6, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tc, "check", checker, NULL, sc, sizeof(sc), 7, KW_AFFINITY_ANY);
    started = kw_arch_start_secondaries();
    for (c = 0; c < N; c++)
        if (started & (1u << c))
            (void)kw_thread_create(&spin[c], "spin", spinner, (void *)(uintptr_t)c, sspin[c], sizeof(sspin[c]), 8, 1u << c);
    for (c = 0; c < 2; c++)
        (void)kw_thread_create(&treg[c], "reg", regs, (void *)(uintptr_t)c, sreg[c], sizeof(sreg[c]), 9, 1u);
    kw_kernel_start();
    return 0;
}
