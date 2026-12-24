/* kw-rtos, RV32: what an image needs besides its reset code and what needs no kernel: the handler stacks and a delay.
 * Never compiled for the target: a compiler front end has checked it. */
#include "kw/kw_arch.h"

/* Core c uses the bytes from its top, kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE, downwards. The linker script
 * places the array and checks its size. */
KW_USED __attribute__((section(".kw_hstack"), aligned(16)))
uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#define KW_RV_MHZ ((KW_CFG_CPU_HZ + 999999u) / 1000000u)        /* rounded up: never too short */

/* A turn takes at least KW_ARCH_BUSY_CYCLES_MIN cycles, more on a slow memory: the wait is only ever too long. */
void kw_arch_busy_wait(uint32_t us)
{
    volatile uint32_t n = us * KW_RV_MHZ / KW_ARCH_BUSY_CYCLES_MIN + 1u;

    while (n--)
        __asm__ volatile("nop");
}
