/* kw-rtos, Cortex-M: what an image needs besides its reset code and what needs no kernel: the handler stacks, a delay,
 * the FPU switch.
 * kw-rtos Cortex-M 이미지에서 리셋 코드 외에 필요하고 커널 없이 쓸 수 있는 핸들러 스택, 지연, FPU 전환을 제공한다. */
#include <kw/kw_arch.h>
#include "kw_arm_scs.h"

/* Core c uses the bytes from its top, kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE, downwards. The linker script
 * places the array and checks its size.
 * 코어 c는 스택 맨 위인 kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE부터 아래로 사용한다. 링커 스크립트가 배열을 배치하고
 * 크기를 검사한다. */
KW_USED __attribute__((section(".kw_hstack"), aligned(8)))
uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#define KW_ARM_MHZ ((KW_CFG_CPU_HZ + 999999u) / 1000000u)       /* rounded up: never too short / 너무 짧아지지 않도록 올림한다. */

/* A turn takes at least KW_ARCH_BUSY_CYCLES_MIN cycles, more on a slow memory: the wait is only ever too long.
 * 반복 한 번에 최소 KW_ARCH_BUSY_CYCLES_MIN사이클이 걸리며 느린 메모리에서는 더 걸린다. 따라서 대기가 길어질 수는 있어도
 * 짧아지지는 않는다. */
void kw_arch_busy_wait(uint32_t us)
{
#ifdef kw_board_time_us32
    /* The initial reading may be just before a microsecond boundary. Wait through it.
     * 시작 시각을 읽은 직후 마이크로초 경계가 올 수 있으므로 그 경계까지 포함한다. */
    uint32_t start = kw_board_time_us32();

    while (us && kw_board_time_us32() - start <= us)
        __asm volatile("nop");
#else
    volatile uint32_t n = us * KW_ARM_MHZ / KW_ARCH_BUSY_CYCLES_MIN + 1u;

    while (n--)
        __asm volatile("nop");
#endif
}

#if defined(__ARM_ARCH_7EM__)
/* From the reset code of every core, before any C code that may use the FPU.
 * 각 코어의 리셋 코드에서 FPU를 쓸 수 있는 C 코드보다 먼저 호출한다. */
KW_USED void kw_arm_cpu_init(void)
{
#if KW_CFG_FPU
    SCB_CPACR |= 0xFu << 20;            /* CP10, CP11: full access; FPCCR stays at reset (lazy stacking)
                                         * CP10, CP11에 전체 접근을 허용한다. FPCCR은 리셋 값으로 두어 지연 스태킹을 쓴다. */
#else
    SCB_CPACR &= ~(0xFu << 20);         /* a stray FP instruction faults (NOCP) / 의도치 않은 FP 명령은 폴트(NOCP)를 일으킨다. */
#endif
    kw_arm_dsb();
    kw_arm_isb();
}
#endif
