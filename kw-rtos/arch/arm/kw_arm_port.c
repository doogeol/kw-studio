/* kw-rtos port: ARMv7-M (Cortex-M3). Context switch, tick, core start.
 *
 * Threads run in thread mode on PSP; handlers run on each core's own MSP.
 * The kernel spinlock uses LDREX/STREX (via compiler atomics), which is only
 * correct across cores if the SoC bus implements a GLOBAL exclusive monitor
 * for the RAM holding kernel data. */
#include "kw_internal.h"
#include "kw/kw_fault.h"
#include "kw/linker.h"

#define SCB_SHPR3 (*(volatile uint32_t *)0xE000ED20u)
#define SYST_CSR  (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR  (*(volatile uint32_t *)0xE000E014u)
#define SYST_CVR  (*(volatile uint32_t *)0xE000E018u)

#define SCB_SHCSR (*(volatile uint32_t *)0xE000ED24u)
#define SCB_CFSR  (*(volatile uint32_t *)0xE000ED28u)
#define SCB_HFSR  (*(volatile uint32_t *)0xE000ED2Cu)
#define SCB_MMFAR (*(volatile uint32_t *)0xE000ED34u)
#define SCB_BFAR  (*(volatile uint32_t *)0xE000ED38u)
#define DEMCR     (*(volatile uint32_t *)0xE000EDFCu)
#define DWT_CTRL  (*(volatile uint32_t *)0xE0001000u)
#define MPU_TYPE  (*(volatile uint32_t *)0xE000ED90u)
#define MPU_CTRL  (*(volatile uint32_t *)0xE000ED94u)
#define MPU_RNR   (*(volatile uint32_t *)0xE000ED98u)
#define MPU_RBAR  (*(volatile uint32_t *)0xE000ED9Cu)
#define MPU_RASR  (*(volatile uint32_t *)0xE000EDA0u)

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
void *kw_arch_stack_init(kw_thread_t *t, void *stack_top)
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
uint32_t *kw_arch_start_prepare(void);
KW_USED uint32_t *kw_arch_start_prepare(void)
{
    uint32_t core = kw_board_core_id();

    /* PendSV and SysTick at the lowest urgency: the context switch never
     * preempts another handler. */
    SCB_SHPR3 |= 0xFFFF0000u;
    SYST_RVR = (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ) - 1u;
    SYST_CVR = 0;
    SYST_CSR = 7u;              /* core clock, interrupt on, enabled */

    /* Separate MemManage, BusFault and UsageFault handlers, so that a fault
     * is reported with its real cause instead of a generic HardFault. */
    SCB_SHCSR |= 7u << 16;
    /* Cycle counter for CPU time accounting (ignored if the SoC has none). */
    DEMCR |= 1u << 24;
    DWT_CTRL |= 1u;
#if KW_CFG_MPU_STACK_GUARD
    if ((MPU_TYPE >> 8) & 0xFFu) {
        kw_arch_mpu_guard(&kw_cpu_ptr(core)->idle);
        MPU_CTRL = 5u;          /* enable, keep the default map for the rest */
    }
#endif
    return &idle_stacks[core][IDLE_WORDS];
}

/* Become this core's idle thread: move thread mode onto PSP (the idle
 * stack), unmask interrupts and enter the idle loop. The PendSV pended by
 * kw_kernel_start() then switches to the first ready thread. */
__attribute__((naked)) void kw_arch_start(kw_thread_t *idle)
{
    (void)idle;
    __asm volatile(
        "bl   kw_arch_start_prepare \n"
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

/* ---- idle -------------------------------------------------------------- */
void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS
    /* Stop this core's periodic tick while it has nothing to run. With
     * interrupts masked, WFI still wakes on a pending interrupt, which is
     * then taken after the tick is running again. */
    __asm volatile("cpsid i");
    SYST_CSR = 0;
    __asm volatile("wfi");
    SYST_CVR = 0;
    SYST_CSR = 7u;
    __asm volatile("cpsie i\n isb");
#else
    __asm volatile("wfi");
#endif
}

uint64_t kw_arch_time_us(void)
{
#if KW_CFG_TICKLESS
    return kw_board_clock_cycles() * 1000000u / KW_CFG_CLOCK_HZ;
#else
    return kw_tick_get() * 1000000u / KW_CFG_TICK_HZ;   /* tick resolution */
#endif
}

/* ---- MPU stack guard --------------------------------------------------- */
#if KW_CFG_MPU_STACK_GUARD
/* Region 0: 32 read-only bytes near the bottom of the running thread's
 * stack. A push that reaches them faults immediately. Read-only rather
 * than no-access, so the kernel can still inspect stacks. */
void kw_arch_mpu_guard(kw_thread_t *t)
{
    uint32_t base = t->stack_base
        ? (uint32_t)(uintptr_t)t->stack_base
        : (uint32_t)(uintptr_t)idle_stacks[t->last_cpu];
    MPU_RNR = 0;
    MPU_RASR = 0;
    MPU_RBAR = (base + 4u + 31u) & ~31u;
    MPU_RASR = (1u << 28) | (6u << 24) | (4u << 1) | 1u;   /* XN, RO, 32 bytes */
}
#endif

/* ---- faults ------------------------------------------------------------ */
/* Called by the handlers below with the stack frame the CPU saved. */
void kw_arch_fault(uint32_t *frame, uint32_t exc_return);
KW_USED void kw_arch_fault(uint32_t *frame, uint32_t exc_return)
{
    kw_fault_info_t f;
    uint32_t ipsr, mask;
    uint32_t core = kw_board_core_id();
    uint32_t i;

    for (i = 0; i < sizeof(f); i++)
        ((uint8_t *)&f)[i] = 0;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
#if KW_CFG_KERNEL_IRQ_PRIO
    __asm volatile("mrs %0, basepri" : "=r"(mask));
#else
    __asm volatile("mrs %0, primask" : "=r"(mask));
#endif
    f.vector = (uint8_t)ipsr;
    f.core = (uint8_t)core;
    f.cfsr = SCB_CFSR;
    f.hfsr = SCB_HFSR;
    f.mmfar = SCB_MMFAR;
    f.bfar = SCB_BFAR;
    f.exc_return = exc_return;
    f.from_thread = (exc_return & 8u) != 0;
    f.thread = kw_cpus[core].current;
    f.sp = (uint32_t)(uintptr_t)frame + 32u;
    /* If saving the registers itself faulted, the frame holds nothing. */
    f.frame_valid = !(f.cfsr & ((1u << 4) | (1u << 12)));
    if (f.frame_valid) {
        f.r0 = frame[0];
        f.r1 = frame[1];
        f.r2 = frame[2];
        f.r3 = frame[3];
        f.r12 = frame[4];
        f.lr = frame[5];
        f.pc = frame[6];
        f.xpsr = frame[7];
    }

    if (kw_fault_handle(&f, mask != 0) == KW_FAULT_KILL_THREAD) {
        kw_thread_t *t = f.thread;
        /* Give the dead thread a sane stack pointer: the context switch
         * that removes it still pushes onto its stack. */
        uint32_t psp = ((uint32_t)(uintptr_t)t->stack_base + t->stack_size - 64u) & ~7u;
        __asm volatile("msr psp, %0" : : "r"(psp));
        SCB_CFSR = f.cfsr;              /* write-one-to-clear */
        SCB_HFSR = f.hfsr;
        (void)kw_thread_abort(t);       /* pends the switch; taken on return */
        return;
    }
    kw_fatal_hook(4, f.thread);
    for (;;) { }
}

#define KW_FAULT_HANDLER(name) \
    void name(void); \
    __attribute__((naked)) void name(void) \
    { \
        __asm volatile("tst   lr, #4       \n" \
                       "ite   eq           \n" \
                       "mrseq r0, msp      \n" \
                       "mrsne r0, psp      \n" \
                       "mov   r1, lr       \n" \
                       "b     kw_arch_fault\n"); \
    }

KW_FAULT_HANDLER(HardFault_Handler)
KW_FAULT_HANDLER(MemManage_Handler)
KW_FAULT_HANDLER(BusFault_Handler)
KW_FAULT_HANDLER(UsageFault_Handler)

void SysTick_Handler(void);
void SysTick_Handler(void)
{
    kw_tick_isr();
}
