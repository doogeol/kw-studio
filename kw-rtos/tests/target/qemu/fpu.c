/* The FPU context (KW_CFG_FPU, Cortex-M4F and M7F): three threads that hold numbers in all of s0 to s31 and in FPSCR, one
 * that never touches the FPU, and two interrupt handlers, one inside the other, that use every FP register themselves. Every
 * tick, every interrupt and every yield is a chance to lose a register. The hardware saves s0 to s15 and FPSCR only when the
 * next context touches the FPU (lazy stacking: DDI 0403, B1.5.7), the switch s16 to s31.
 *
 * Then a thread with an FP context faults and is removed while that lazy save is still open: the frame it points to is gone,
 * and no register of another thread may go with it.
 * FPU 문맥(KW_CFG_FPU, Cortex-M4F와 M7F)을 시험한다. 스레드 세 개가 s0~s31 전체와 FPSCR에 값을 유지하고 하나는 FPU를 전혀 쓰지
 * 않는다. 서로 중첩된 인터럽트 핸들러 두 개도 FP 레지스터를 모두 쓴다. 틱, 인터럽트, yield마다 레지스터가 유실될 수 있다.
 * 하드웨어는 다음 문맥에서 FPU를 쓸 때만 s0~s15와 FPSCR을 저장하며(지연 스태킹, DDI 0403, B1.5.7) 전환 코드가 s16~s31을
 * 저장한다. 이어서 FP 문맥이 있는 스레드가 지연 저장을 마치기 전에 폴트로 제거된다. 저장할 프레임은 사라져도 다른 스레드의
 * 레지스터까지 유실되면 안 된다. */
#include "../kernel/test_image.h"
#include <kw/kw_fault.h>
#include <kw/drv_arch.h>

#define FPCCR     (*(volatile uint32_t *)0xE000EF34u)
#define TIMER0    ((volatile uint32_t *)KW_DT_TIMER0_REG_BASE)      /* CTRL, VALUE, RELOAD, INTCLEAR
     * 레지스터는 CTRL, VALUE, RELOAD, INTCLEAR다 */
#define TIMER1    ((volatile uint32_t *)KW_DT_TIMER1_REG_BASE)
#define THREADS   3u
#define ROUNDS    60u
#define KILLS     20u

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, lost, handled, nested, kills, plain_frame, fp_frame;

static volatile uint32_t done[THREADS], stop, depth, plain_rounds;
static kw_fault_info_t record;
static volatile uint32_t sp_before;             /* of the thread, at the instruction that faults
                                                 * 폴트가 난 명령에서 스레드의 값 */
static kw_thread_t tf[THREADS], tplain, tmain, tbad;
static uint32_t sf[THREADS][256], splain[96], smain[256], sbad[256];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

/* Puts seed + n into s<n> and `fpscr` into FPSCR, turns `loops` times, then returns the number of registers that hold
 * something else; r4 to r11 are checked by ../kernel/app.c. `call`: kw_thread_yield(), or NULL: a call may change s0 to s15
 * and FPSCR's flags, so only the others are compared then.
 * s<n>에 seed + n, FPSCR에 `fpscr`을 넣고 `loops`번 돈 뒤 값이 바뀐 레지스터 수를 반환한다. r4~r11은 ../kernel/app.c가
 * 검사한다. `call`은 kw_thread_yield() 또는 NULL이다. 호출하면 s0~s15와 FPSCR의 플래그가 바뀔 수 있어 그때는 나머지만
 * 비교한다. */
__attribute__((naked, noinline)) static uint32_t fp_spin(uint32_t seed, uint32_t fpscr, uint32_t loops, void (*call)(void))
{
    (void)seed; (void)fpscr; (void)loops; (void)call;
    __asm volatile(
        ".syntax unified\n"
        "    push  {r4-r9, lr}\n    sub   sp, #4\n    vpush {s16-s31}\n"
        "    mov   r4, r0\n    mov   r5, r1\n    mov   r6, r2\n    mov   r7, r3\n"
        "    vmsr  fpscr, r5\n"
        "    sub   sp, #128\n"
        "    mov   r1, sp\n    mov   r2, #32\n"
        "1:  str   r0, [r1], #4\n    adds  r0, #1\n    subs  r2, #1\n    bne   1b\n"
        "    vldm  sp, {s0-s31}\n"
        "    cbz   r7, 3f\n"
        "2:  blx   r7\n    subs  r6, #1\n    bne   2b\n    b     4f\n"
        "3:  subs  r6, #1\n    bne   3b\n"
        "4:  vstm  sp, {s0-s31}\n"
        "    movs  r0, #0\n"
        "    movs  r2, #0\n"
        "    cbz   r7, 5f\n    movs  r2, #16\n"
        "5:  ldr   r3, [sp, r2, lsl #2]\n    adds  r1, r4, r2\n    cmp   r3, r1\n    it    ne\n    addne r0, #1\n"
        "    adds  r2, #1\n    cmp   r2, #32\n    bne   5b\n"
        "    cbnz  r7, 6f\n"
        "    vmrs  r3, fpscr\n    cmp   r3, r5\n    it    ne\n    addne r0, #1\n"
        "6:  movs  r3, #0\n    vmsr  fpscr, r3\n"
        "    add   sp, #128\n    vpop  {s16-s31}\n    add   sp, #4\n    pop   {r4-r9, pc}\n");
}

static uint32_t fpca(void) { uint32_t c; __asm volatile("mrs %0, control" : "=r"(c)); return (c >> 2) & 1u; }

static void fp_thread(void *arg)
{
    uint32_t n = (uint32_t)(uintptr_t)arg, i, wrong;

    for (i = 0; !stop; i++) {
        /* FPSCR: another rounding mode (bits 23:22) and other flags (bits 4:0) in every thread
         * FPSCR의 반올림 모드(비트 23:22)와 플래그(비트 4:0)를 스레드마다 다르게 한다 */
        wrong = fp_spin(0x10000u * (n + 1u) + 0x100u * (i & 0xFFu), (n + 1u) << 22 | (n + 1u), 700u + 111u * n, NULL);
        wrong += fp_spin(0x20000000u * (n + 1u) + 0x100u * (i & 0xFFu), 0, 3, kw_thread_yield);
        if (wrong) {
            lost += wrong;
            finish(0xE001);
        }
        done[n]++;
    }
}

/* No FP instruction: its frames stay small, whatever the others do.
 * FP 명령이 없으므로 다른 스레드가 무엇을 하든 프레임은 작게 유지된다. */
static void plain_thread(void *arg)
{
    (void)arg;
    while (!stop) {
        MUST(fpca() == 0u);
        plain_rounds++;
    }
}

/* Every FP register gets a number of the handler; the CPU has to save those of the thread first.
 * 모든 FP 레지스터에 핸들러의 값을 넣는다. CPU가 먼저 스레드의 값을 저장해야 한다. */
static void scribble(uint32_t pattern)
{
    uint32_t wrong = fp_spin(pattern, 1u << 24, 5, NULL);        /* 1 << 24: flush to zero / 1 << 24는 0으로 처리하는 모드다 */
    float x = (float)pattern;

    __asm volatile("" : "+t"(x));
    if (wrong || (uint32_t)x != (pattern & 0xFFFFFFu))
        finish(0xE002);
}

void kw_irq_dispatch(uint32_t line)
{
    if (line == KW_DT_TIMER1_IRQ) {             /* the more urgent one / 우선순위가 더 높은 쪽 */
        TIMER1[3] = 1u;
        nested += depth;
        scribble(0x00770000u);
    } else {
        TIMER0[3] = 1u;
        depth = 1;
        scribble(0x00550000u);
        depth = 0;
    }
    handled++;
}

int kw_fault_hook(const kw_fault_info_t *f)
{
    record = *f;
    return KW_FAULT_KILL_THREAD;
}

static void bad_thread(void *arg)
{
    if (arg)
        (void)fp_spin(0xBAD00000u, 0, 2, NULL);         /* an FP context from here on / 여기서부터 FP 문맥이 생긴다 */
    __asm volatile("str sp, [%0]\n    udf #1" : : "r"(&sp_before) : "memory");
}

static void main_thread(void *arg)
{
    uint32_t i, n, key;

    (void)arg;
    TIMER1[0] = 0;
    TIMER1[1] = TIMER1[2] = 7919u;
    TIMER1[3] = 1u;
    TIMER1[0] = 9u;
    TIMER0[1] = TIMER0[2] = 5003u;              /* before its line is on: the handlers take longer than the period of bench.c
                                                 * 핸들러 실행 시간이 bench.c의 주기보다 길어 라인을 켜기 전에 처리한다 */
    MUST(kw_arch_irq_enable(TEST_LINE, 3) == KW_OK && kw_arch_irq_enable(KW_DT_TIMER1_IRQ, 1) == KW_OK);
    do {
        (void)kw_thread_sleep(2);
        for (n = 0, i = ROUNDS; n < THREADS; n++)
            i = done[n] < i ? done[n] : i;
    } while (i < ROUNDS);
    MUST(plain_rounds > 0u && handled > 100u && nested > 0u);

    for (i = 0; i < KILLS; i++) {
        uint32_t before[THREADS], fp = i & 1u;

        for (n = 0; n < THREADS; n++)
            before[n] = done[n];
        MUST(kw_thread_create(&tbad, "bad", bad_thread, (void *)(uintptr_t)fp, sbad, sizeof(sbad), 3, KW_AFFINITY_ANY) == KW_OK);
        MUST(kw_thread_join(&tbad, 200) == KW_OK && kw_fault_count == i + 1u);
        MUST(record.vector == KW_FAULT_USAGE && record.recoverable && record.frame_valid && !record.stack_overflow);
        /* The frame of a thread with FP context is 72 bytes longer; the record has the stack pointer before it.
         * FP 문맥이 있는 스레드의 프레임은 72바이트 더 길다. 기록에는 프레임 저장 전의 스택 포인터가 들어간다. */
        MUST(record.exc_return == (fp ? 0xFFFFFFEDu : 0xFFFFFFFDu));
        MUST(record.sp == sp_before);
        key = kw_irq_lock();
        MUST((FPCCR & 1u) == 0u || fpca());     /* no save is open that points into the dead stack
                                                 * 종료된 스택을 가리키는 미완료 저장 작업이 없다 */
        kw_irq_unlock(key);
        fp_frame += fp;
        plain_frame += 1u - fp;
        for (n = 0; n < sizeof(sbad) / 4u; n++)
            sbad[n] = 0xA5A5A5A5u;
        (void)kw_thread_sleep(3);
        for (n = 0; n < sizeof(sbad) / 4u; n++)
            MUST(sbad[n] == 0xA5A5A5A5u);       /* nobody writes registers into memory that has another owner now
                                                 * 소유자가 바뀐 메모리에 아무도 레지스터를 쓰지 않는다 */
        for (n = 0; n < THREADS; n++)
            while (done[n] == before[n])
                (void)kw_thread_sleep(1);
        kills++;
    }
    finish(0);
}

int main(void)
{
    uint32_t n;

    MUST(fp_spin(0x40000000u, 0, 1, NULL) == 0u);       /* boot code may use the FPU as well / 부트 코드도 FPU를 쓸 수 있다 */
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    for (n = 0; n < THREADS; n++)
        (void)kw_thread_create(&tf[n], "fp", fp_thread, (void *)(uintptr_t)n, sf[n], sizeof(sf[n]), 8, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tplain, "plain", plain_thread, NULL, splain, sizeof(splain), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
