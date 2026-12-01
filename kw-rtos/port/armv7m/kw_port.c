/* kw-rtos port: ARMv7-M (Cortex-M3). Context switch, tick, core start.
 *
 * Threads run in thread mode on PSP; handlers run on each core's own MSP.
 * The kernel spinlock uses LDREX/STREX (via compiler atomics), which is only
 * correct across cores if the SoC bus implements a GLOBAL exclusive monitor
 * for the RAM holding kernel data. */
#include "kw_internal.h"

#define SCB_SHPR3 (*(volatile uint32_t *)0xE000ED20u)
#define SYST_CSR  (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR  (*(volatile uint32_t *)0xE000E014u)
#define SYST_CVR  (*(volatile uint32_t *)0xE000E018u)

#define IDLE_WORDS (KW_CFG_IDLE_STACK_SIZE / 4)
static uint32_t idle_stacks[KW_CFG_NUM_CORES][IDLE_WORDS]
    __attribute__((aligned(8)));

static void thread_return_trap(void)
{
    kw_fatal_hook(2, 0);
    for (;;) { }
}

/* Build the frame PendSV_Handler restores: r4-r11, then the hardware
 * exception frame r0-r3, r12, lr, pc, xpsr. */
void *kw_port_stack_init(kw_thread_t *t, void *stack_top)
{
    uint32_t *sp = (uint32_t *)((uintptr_t)stack_top & ~(uintptr_t)7u);
    int i;

    *--sp = 0x01000000u;                                    /* xPSR: Thumb */
    *--sp = (uint32_t)(uintptr_t)kw_thread_trampoline & ~1u; /* pc */
    *--sp = (uint32_t)(uintptr_t)thread_return_trap;         /* lr */
    *--sp = 0;                                               /* r12 */
    *--sp = 0;                                               /* r3 */
    *--sp = 0;                                               /* r2 */
    *--sp = 0;                                               /* r1 */
    *--sp = (uint32_t)(uintptr_t)t;                          /* r0 */
    for (i = 0; i < 8; i++)
        *--sp = 0;                                           /* r11..r4 */
    return sp;
}

/* Runs on the starting core with interrupts masked. Returns the top of this
 * core's idle stack. */
uint32_t *kw_port_start_prepare(void);
uint32_t *kw_port_start_prepare(void)
{
    uint32_t core = kw_board_core_id();

    /* PendSV and SysTick at the lowest urgency: the context switch never
     * preempts another handler. */
    SCB_SHPR3 |= 0xFFFF0000u;
    SYST_RVR = (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ) - 1u;
    SYST_CVR = 0;
    SYST_CSR = 7u;              /* core clock, interrupt on, enabled */
    return &idle_stacks[core][IDLE_WORDS];
}

/* Become this core's idle thread: move thread mode onto PSP (the idle
 * stack), unmask interrupts and enter the idle loop. The PendSV pended by
 * kw_kernel_start() then switches to the first ready thread. */
__attribute__((naked)) void kw_port_start(kw_thread_t *idle)
{
    (void)idle;
    __asm volatile(
        "bl   kw_port_start_prepare \n"
        "msr  psp, r0               \n"
        "movs r0, #2                \n"
        "msr  control, r0           \n"
        "isb                        \n"
        "movs r0, #0                \n"
        "msr  basepri, r0           \n"
        "cpsie i                    \n"
        "isb                        \n"
        "bl   kw_idle_loop          \n"
        "b    .                     \n");
}

__attribute__((naked)) void PendSV_Handler(void)
{
    __asm volatile(
        "mrs   r0, psp              \n"
        "stmdb r0!, {r4-r11}        \n"   /* context is now complete */
        "push  {r3, lr}             \n"   /* keep MSP 8-byte aligned */
        "bl    kw_sched_swap        \n"   /* r0 = next thread's sp */
        "pop   {r3, lr}             \n"
        "ldmia r0!, {r4-r11}        \n"
        "msr   psp, r0              \n"
        "bx    lr                   \n");
}

void SysTick_Handler(void);
void SysTick_Handler(void)
{
    kw_tick_isr();
}
