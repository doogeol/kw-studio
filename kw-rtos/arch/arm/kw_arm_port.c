/* kw-rtos, Cortex-M: first context of a thread, start of a core, tick, idle, time. */
#include "kw_internal.h"
#if KW_CFG_LOG_LEVEL > 0 && KW_CFG_TICKLESS
#include <kw/log.h>
#endif
#include "kw_arm_scs.h"

KW_NOINIT __attribute__((aligned(8))) uint32_t kw_arm_istack[KW_CFG_NUM_CORES][(KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG) / 4];

static void thread_return_trap(void)
{
    kw_fatal_hook(2, NULL);
    for (;;) { }
}

/* r4-r11, [EXC_RETURN with an FPU], then the hardware frame r0-r3, r12, lr, pc, xpsr. */
void *kw_arch_stack_init(kw_thread_t *t, void *stack_top)
{
    uint32_t *sp = (uint32_t *)((uintptr_t)stack_top & ~(uintptr_t)7u) - 8;
    uint32_t i;

    for (i = 1; i < 5; i++)
        sp[i] = 0;                                              /* r1-r3, r12 */
    sp[0] = (uint32_t)(uintptr_t)t;                             /* r0 */
    sp[5] = (uint32_t)(uintptr_t)thread_return_trap;            /* lr */
    sp[6] = (uint32_t)(uintptr_t)kw_thread_trampoline & ~1u;    /* pc */
    sp[7] = 0x01000000u;                                        /* xpsr: Thumb */
#if KW_CFG_FPU
    *--sp = 0xFFFFFFFDu;                                        /* EXC_RETURN: thread, PSP, no FP frame */
#endif
    for (i = 0; i < 8; i++)
        *--sp = 0;                                              /* r11..r4 */
    return sp;
}

KW_USED uint32_t *kw_arm_start_prepare(void)
{
    uint32_t core = kw_arch_core_id();

    kw_soc_core_init();
    SCB_SHPR3 |= 0xFFFF0000u;           /* PendSV, SysTick: lowest urgency, before either can fire */
#if !KW_ARM_V6M
    SCB_CCR |= 1u << 9;                 /* STKALIGN: SP is a multiple of 8 in every handler. An early Cortex-M3 leaves
                                         * reset without it */
    SCB_SHCSR |= 7u << 16;              /* MemManage, BusFault, UsageFault: exceptions of their own */
    DEMCR |= 1u << 24;                  /* TRCENA */
    if (!(DWT_CTRL & (1u << 25)))       /* NOCYCCNT clear: there is a cycle counter */
        DWT_CTRL |= 1u;
#endif
#if KW_CFG_ARM_CACHE
    kw_arm_cache_init();
#endif
    kw_arm_irq_init();
#if KW_CFG_MPU_STACK_GUARD
    kw_arm_mpu_init(core);
#endif
#if KW_ARM_SYSTICK
    SYST_RVR = KW_CFG_CPU_HZ / KW_CFG_TICK_HZ - 1u;
    SYST_CVR = 0;
    SYST_CSR = 7u;                      /* core clock, interrupt, enabled */
#endif
    return &kw_arm_istack[core][(KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG) / 4];
}

KW_USED uint32_t *kw_arm_hstack_top(void)
{
    return (uint32_t *)(void *)(kw_arch_hstack[kw_arch_core_id()] + KW_CFG_HANDLER_STACK_SIZE);
}

#if KW_ARM_SYSTICK
void SysTick_Handler(void);
KW_USED void SysTick_Handler(void) { kw_tick_isr(); }
#endif

void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS && KW_ARM_SYSTICK
    /* PRIMASK does not prevent the wake-up; the interrupt is taken after the tick runs again. */
    __asm volatile("cpsid i" : : : "memory");
    SYST_CSR = 0;
#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();                      /* masked: no handler can store a record between this look and the sleep */
#endif
    __asm volatile("dsb sy\n wfi" : : : "memory");
    SYST_CVR = 0;
    SYST_CSR = 7u;
    __asm volatile("cpsie i\n isb" : : : "memory");
#else
    __asm volatile("dsb sy\n wfi" : : : "memory");
#endif
}

/* No 64-bit division: KW_CFG_TICK_HZ divides 1000000 (kw_config.h). */
uint64_t kw_arch_time_us(void) { return kw_tick_get() * (1000000u / KW_CFG_TICK_HZ); }
