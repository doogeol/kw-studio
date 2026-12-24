/* kw-rtos, Cortex-M: what an image needs besides its reset code and what needs no kernel: the handler stacks, a delay,
 * the FPU switch. */
#include <kw/kw_arch.h>
#include "kw_arm_scs.h"

/* Core c uses the bytes from its top, kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE, downwards. The linker script
 * places the array and checks its size. */
KW_USED __attribute__((section(".kw_hstack"), aligned(8)))
uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#define KW_ARM_MHZ ((KW_CFG_CPU_HZ + 999999u) / 1000000u)       /* rounded up: never too short */

/* A turn takes at least KW_ARCH_BUSY_CYCLES_MIN cycles, more on a slow memory: the wait is only ever too long. */
void kw_arch_busy_wait(uint32_t us)
{
    volatile uint32_t n = us * KW_ARM_MHZ / KW_ARCH_BUSY_CYCLES_MIN + 1u;

    while (n--)
        __asm volatile("nop");
}

#if defined(__ARM_ARCH_7EM__)
/* From the reset code of every core, before any C code that may use the FPU. */
KW_USED void kw_arm_cpu_init(void)
{
#if KW_CFG_FPU
    SCB_CPACR |= 0xFu << 20;            /* CP10, CP11: full access; FPCCR stays at reset (lazy stacking) */
#else
    SCB_CPACR &= ~(0xFu << 20);         /* a stray FP instruction faults (NOCP) */
#endif
    kw_arm_dsb();
    kw_arm_isb();
}
#endif
