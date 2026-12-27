/* The stack guard where the stack ends exactly: a thread stops with its stack pointer `room` bytes above the guard and is
 * switched away from by the tick, for every room from 0 to 256 bytes. With too little of it the exception frame of the CPU
 * (32 or 104 bytes) or what the switch saves behind it (32 to 100 bytes) does not fit any more. In each case either the
 * thread goes on with its registers whole, or it is reported as out of stack and removed. The system goes on in both, and
 * nothing is written below the stack.
 * 스택 끝의 정확한 경계에서 스택 가드를 시험한다. `room`을 0~256바이트로 바꾸며 스레드가 가드 위로 그만큼 남긴 위치에 스택
 * 포인터를 두고 멈추면 틱이 다른 스레드로 전환한다. 공간이 부족하면 CPU 예외 프레임(32 또는 104바이트)이나 그 뒤에 전환 코드가
 * 저장할 내용(32~100바이트)이 들어가지 않는다. 각 경우에 스레드는 레지스터를 온전히 유지한 채 계속 실행하거나 스택 부족으로
 * 보고돼 제거돼야 한다. 어느 쪽이든 시스템은 계속 동작하고 스택 아래에는 아무것도 쓰지 않는다. */
#include "test_image.h"
#include <kw/kw_fault.h>

#define WORDS 240u

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, survived, removed, last_removed, first_survived;

static volatile uint32_t passed, turns, room, with_fp;
static kw_thread_t tedge, tother, tmain;
#define SPACE 128u                              /* words below the stack that nobody may write
                                                 * 아무도 쓰면 안 되는 스택 아래의 워드들 */
static uint32_t m[SPACE + 64u + WORDS] __attribute__((aligned(256)));
static uint32_t *stack_of_edge;
static uint32_t sother[KW_ARCH_STACK_MIN_WORDS + 64u], smain[KW_ARCH_STACK_MIN_WORDS + 168u];

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)thread;
    failed_at = room;                           /* the system has stopped / 시스템이 멈췄다 */
    finish(0xF000u + (uint32_t)code);
}

/* The end of the guard, as in kw_arm_mpu.c: 32 bytes from the first border of 32 above the magic word on; with an FPU 128
 * bytes.
 * kw_arm_mpu.c와 같은 가드 끝 위치다. 매직 워드 위의 첫 32바이트 경계부터 32바이트이며 FPU가 있으면 128바이트다. */
static uint32_t guard_end(void)
{
    uint32_t base = (uint32_t)(uintptr_t)stack_of_edge;

    return KW_CFG_FPU ? ((base + 127u) & ~127u) + 128u : ((base + 35u) & ~31u) + 32u;
}

/* The stack pointer in the record. If the frame of the CPU did not fit: the one before it. If that did and the registers of
 * the switch did not: the one that the switch needed, below r4 to r11, with an FPU also the exception return value and, for
 * a thread with an FP context, s16 to s31.
 * 기록에 남는 스택 포인터다. CPU 프레임이 들어가지 않았으면 프레임 저장 전의 값이다. 프레임은 들어갔으나 전환 레지스터가
 * 들어가지 않았으면 전환에 필요했던 값이다. r4~r11 아래이며 FPU가 있으면 예외 복귀 값도 포함하고 FP 문맥이 있는 스레드에서는
 * s16~s31까지 포함한다. */
static uint32_t sp_of_record(int frame_fits)
{
    uint32_t size = with_fp ? 104u : 32u, frame = (guard_end() + room - size) & ~7u;

    return frame_fits ? frame - 32u - (KW_CFG_FPU ? 4u : 0u) - (with_fp ? 64u : 0u) : frame + size;
}

int kw_fault_hook(const kw_fault_info_t *f)
{
#if KW_CFG_FPU
    volatile float x = (float)f->sp;            /* a hook may use the FPU, also when the frame of the thread is not whole
                                                 * 스레드의 프레임이 불완전할 때도 훅이 FPU를 쓸 수 있다 */

    if (x < 1.0f)
        finish(0xE003);
#endif
    if (f->thread != &tedge || !f->stack_overflow || !f->from_thread || !f->recoverable)
        finish(0xE001);
    if (f->sp != sp_of_record(f->frame_valid))
        finish(0xE004);
    return KW_FAULT_KILL_THREAD;
}

/* Puts the stack pointer to `sp`, holds numbers in r4 to r11 (and with `fp` in four FP registers) until *clock has moved on
 * by 3, returns 0 if they are still there. ARMv6-M instructions.
 * 스택 포인터를 `sp`로 설정한다. *clock이 3만큼 진행할 때까지 r4~r11과 `fp`가 있으면 FP 레지스터 4개에도 숫자를 유지하고
 * 그대로면 0을 반환한다. ARMv6-M 명령을 쓴다. */
__attribute__((naked, noinline)) static uint32_t sit(uint32_t sp, volatile uint32_t *clock, uint32_t fp)
{
    (void)sp; (void)clock; (void)fp;
    __asm volatile(
        ".syntax unified\n"
        "    push  {r4-r7, lr}\n"
        "    mov   r4, r8\n    mov   r5, r9\n    mov   r6, r10\n    mov   r7, r11\n    push  {r4-r7}\n"
        "    mov   r12, sp\n    mov   sp, r0\n"
        "    movs  r3, #0x11\n    adds  r4, r3, #1\n    mov   r8, r4\n    adds  r4, #1\n    mov   r9, r4\n"
        "    adds  r4, #1\n    mov   r10, r4\n    adds  r4, #1\n    mov   r11, r4\n"
        "    movs  r4, #0x44\n    movs  r5, #0x55\n    movs  r6, #0x66\n    movs  r7, #0x77\n"
#if KW_CFG_FPU
        "    cmp   r2, #0\n    beq   1f\n    vmov  s0, r4\n    vmov  s15, r5\n    vmov  s16, r6\n    vmov  s31, r7\n"
#endif
        "1:  ldr   r3, [r1]\n    adds  r3, #3\n"
        "2:  ldr   r0, [r1]\n    cmp   r0, r3\n    bmi   2b\n"
        "    mov   sp, r12\n    movs  r0, #1\n"
        "    cmp   r4, #0x44\n    bne   9f\n    cmp   r5, #0x55\n    bne   9f\n"
        "    cmp   r6, #0x66\n    bne   9f\n    cmp   r7, #0x77\n    bne   9f\n"
        "    mov   r3, r8\n    cmp   r3, #0x12\n    bne   9f\n    mov   r3, r9\n    cmp   r3, #0x13\n    bne   9f\n"
        "    mov   r3, r10\n    cmp   r3, #0x14\n    bne   9f\n    mov   r3, r11\n    cmp   r3, #0x15\n    bne   9f\n"
#if KW_CFG_FPU
        "    cmp   r2, #0\n    beq   8f\n"
        "    vmov  r3, s0\n    cmp   r3, r4\n    bne   9f\n    vmov  r3, s15\n    cmp   r3, r5\n    bne   9f\n"
        "    vmov  r3, s16\n    cmp   r3, r6\n    bne   9f\n    vmov  r3, s31\n    cmp   r3, r7\n    bne   9f\n"
#endif
        "8:  movs  r0, #0\n"
        "9:  pop   {r4-r7}\n    mov   r8, r4\n    mov   r9, r5\n    mov   r10, r6\n    mov   r11, r7\n"
        "    pop   {r4-r7, pc}\n");
}

static void edge(void *arg)
{
    if (sit(guard_end() + room, &turns, (uint32_t)(uintptr_t)arg) != 0u)
        finish(0xE002);
    passed = 1;
}

static void other(void *arg)
{
    (void)arg;
    for (;;)
        turns++;
}

/* Every room with the stack at one place of a 256-byte block (it takes a different part of the bytes for the alignment of the guard).
 * 256바이트 블록 안의 한 위치에 스택을 두고 모든 여유 공간을 시험한다. 위치에 따라 가드 정렬에 쓰이는 바이트 수가 달라진다. */
static void every_room(uint32_t fp)
{
    uint32_t i;

    first_survived = 0;
    with_fp = fp;
    for (room = 0; room <= 256u; room += 4u) {
        passed = 0;
        MUST(kw_thread_create(&tedge, "edge", edge, (void *)(uintptr_t)fp, stack_of_edge, 4u * WORDS, 8, KW_AFFINITY_ANY) == KW_OK);
        MUST(kw_thread_join(&tedge, 100) == KW_OK);
        MUST(kw_fault_count == removed + 1u - passed);
        for (i = 0; i < SPACE; i++)
            MUST(stack_of_edge[(int32_t)i - (int32_t)SPACE] == 0x5A5A5A5Au);
        if (passed) {
            survived++;
            if (!first_survived)
                first_survived = room;
        } else {
            removed++;
            last_removed = room;
            MUST(!first_survived);              /* more room is never worse / 여유 공간이 더 많아져서 나빠지는 경우는 없다 */
        }
    }
    /* What a switched thread needs: the frames of the CPU and of the switch, and at most a pad word.
     * 전환되는 스레드에는 CPU 프레임, 전환 프레임과 최대 한 워드의 패딩이 필요하다. */
    MUST(first_survived >= 64u && first_survived <= (fp ? 212u : 72u));
}

static void main_thread(void *arg)
{
    uint32_t i, place;

    (void)arg;
    for (place = 0; place < 8u; place++) {
        for (i = 0; i < sizeof(m) / sizeof(m[0]); i++)
            m[i] = 0x5A5A5A5Au;
        stack_of_edge = m + SPACE + 8u * place;
        every_room(0);
        if (KW_CFG_FPU)
            every_room(1);
    }
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tother, "other", other, NULL, sother, sizeof(sother), 8, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
