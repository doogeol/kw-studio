/* See port_ctx.h. The naked functions leave the comparison to C: they load the registers, call and store the registers.
 * port_ctx.h를 본다. naked 함수는 레지스터를 읽어 채우고 함수를 호출한 뒤 레지스터를 저장한다. 비교는 C에서 한다. */
#include "port_ctx.h"
#include <kw/kw_config.h>

/* Of a naked function, whose assembly text finds them in their registers.
 * naked 함수의 인수다. 어셈블리 코드가 해당 레지스터에서 찾는다. */
#define UNUSED    __attribute__((unused))
#define ARGUMENTS UNUSED const uint32_t *in, UNUSED uint32_t *out, UNUSED void (*step)(void)

#if defined(__arm__) && !KW_CFG_SIM_BUS
#define WORDS 8u                        /* r4 to r11 / r4~r11 레지스터 */

/* r0 = in, r1 = out, r2 = step. ARMv6-M instructions: r8 to r11 are loaded and stored through r4 to r7.
 * r0 = in, r1 = out, r2 = step이다. ARMv6-M 명령으로 r8~r11을 읽고 쓸 때 r4~r7을 거친다. */
static void __attribute__((naked, noinline)) carry(ARGUMENTS)
{
    __asm__ volatile(
        "push  {r4-r7, lr}\n"
        "mov   r4, r8\n mov r5, r9\n mov r6, r10\n mov r7, r11\n"
        "push  {r1, r4-r7}\n"           /* ten words: the stack stays a multiple of 8
                                         * 10워드이므로 스택은 8의 배수로 유지된다. */
        "ldmia r0!, {r4-r7}\n"
        "mov   r8, r4\n mov r9, r5\n mov r10, r6\n mov r11, r7\n"
        "ldmia r0!, {r4-r7}\n"
        "blx   r2\n"
        "ldr   r1, [sp]\n"
        "mov   r0, r8\n mov r2, r9\n mov r3, r10\n mov r12, r11\n"
        "stmia r1!, {r0, r2, r3}\n"
        "mov   r0, r12\n"
        "stmia r1!, {r0, r4-r7}\n"
        "pop   {r1, r4-r7}\n"
        "mov   r8, r4\n mov r9, r5\n mov r10, r6\n mov r11, r7\n"
        "pop   {r4-r7, pc}\n");
}

#if KW_CFG_FPU
static void __attribute__((naked, noinline)) carry_fpu(ARGUMENTS)
{
    __asm__ volatile(
        "push    {r4, lr}\n"
        "vpush   {s16-s31}\n"
        "mov     r4, r1\n"
        "vldmia  r0, {s16-s31}\n"
        "blx     r2\n"
        "vstmia  r4, {s16-s31}\n"
        "vpop    {s16-s31}\n"
        "pop     {r4, pc}\n");
}
#endif

void __attribute__((naked, noinline)) port_ctx_undefined(void) { __asm__ volatile("udf #0\n bx lr\n"); }

#elif defined(__riscv)
#define WORDS 12u                       /* s0 to s11 / s0~s11 레지스터 */

/* a0 = in, a1 = out, a2 = step.
 * a0 = in, a1 = out, a2 = step이다. */
static void __attribute__((naked, noinline)) carry(ARGUMENTS)
{
    __asm__ volatile(
        "addi sp, sp, -64\n"
        "sw ra, 0(sp)\n   sw a1, 4(sp)\n"
        "sw s0, 8(sp)\n   sw s1, 12(sp)\n  sw s2, 16(sp)\n  sw s3, 20(sp)\n  sw s4, 24(sp)\n   sw s5, 28(sp)\n"
        "sw s6, 32(sp)\n  sw s7, 36(sp)\n  sw s8, 40(sp)\n  sw s9, 44(sp)\n  sw s10, 48(sp)\n  sw s11, 52(sp)\n"
        "lw s0, 0(a0)\n   lw s1, 4(a0)\n   lw s2, 8(a0)\n   lw s3, 12(a0)\n  lw s4, 16(a0)\n   lw s5, 20(a0)\n"
        "lw s6, 24(a0)\n  lw s7, 28(a0)\n  lw s8, 32(a0)\n  lw s9, 36(a0)\n  lw s10, 40(a0)\n  lw s11, 44(a0)\n"
        "jalr a2\n"
        "lw a1, 4(sp)\n"
        "sw s0, 0(a1)\n   sw s1, 4(a1)\n   sw s2, 8(a1)\n   sw s3, 12(a1)\n  sw s4, 16(a1)\n   sw s5, 20(a1)\n"
        "sw s6, 24(a1)\n  sw s7, 28(a1)\n  sw s8, 32(a1)\n  sw s9, 36(a1)\n  sw s10, 40(a1)\n  sw s11, 44(a1)\n"
        "lw ra, 0(sp)\n"
        "lw s0, 8(sp)\n   lw s1, 12(sp)\n  lw s2, 16(sp)\n  lw s3, 20(sp)\n  lw s4, 24(sp)\n   lw s5, 28(sp)\n"
        "lw s6, 32(sp)\n  lw s7, 36(sp)\n  lw s8, 40(sp)\n  lw s9, 44(sp)\n  lw s10, 48(sp)\n  lw s11, 52(sp)\n"
        "addi sp, sp, 64\n"
        "ret\n");
}

/* All zeros is defined as an illegal instruction in the instruction set manual.
 * 명령어 집합 매뉴얼은 모든 비트가 0인 값을 잘못된 명령으로 정의한다. */
void __attribute__((naked, noinline)) port_ctx_undefined(void) { __asm__ volatile(".2byte 0\n .2byte 0\n ret\n"); }

#else   /* the host: its threads keep their registers without the kernel; here the step alone counts
         * 호스트 스레드는 커널 없이도 레지스터를 보존해 여기서는 step만 의미가 있다. */
#define WORDS PORT_CTX_WORDS

static void carry(const uint32_t *in, uint32_t *out, void (*step)(void))
{
    uint32_t i;

    for (i = 0; i < WORDS; i++)
        out[i] = in[i];
    step();
}
#endif

static int same(const uint32_t *a, const uint32_t *b, uint32_t n)
{
    uint32_t i, bad = 0;

    for (i = 0; i < n; i++)
        bad |= a[i] ^ b[i];
    return bad == 0u;
}

int port_ctx_held(const uint32_t *pattern, void (*step)(void))
{
    uint32_t back[PORT_CTX_WORDS];

    carry(pattern, back, step);
    return same(pattern, back, WORDS);
}

#if KW_CFG_FPU
int port_ctx_fpu_held(const uint32_t *pattern, void (*step)(void))
{
    uint32_t back[PORT_CTX_WORDS];

#if KW_CFG_SIM_BUS
    carry(pattern, back, step);
#else
    carry_fpu(pattern, back, step);
#endif
    return same(pattern, back, PORT_CTX_WORDS);
}
#endif
