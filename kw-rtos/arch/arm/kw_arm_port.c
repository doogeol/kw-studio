/* kw-rtos, Cortex-M: first context of a thread, start of a core, tick, idle, time.
 * kw-rtos Cortex-M의 스레드 초기 문맥, 코어 시작, 틱, 유휴 상태, 시간 처리다. */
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

/* r4-r11, [EXC_RETURN with an FPU], then the hardware frame r0-r3, r12, lr, pc, xpsr.
 * r4-r11, FPU가 있으면 EXC_RETURN, 이어서 하드웨어 프레임 r0-r3, r12, lr, pc, xpsr 순이다. */
void *kw_arch_stack_init(kw_thread_t *t, void *stack_top)
{
    uint32_t *sp = (uint32_t *)((uintptr_t)stack_top & ~(uintptr_t)7u) - 8;
    uint32_t i;

    for (i = 1; i < 5; i++)
        sp[i] = 0;                                              /* r1-r3, r12 / 레지스터 r1-r3, r12 */
    sp[0] = (uint32_t)(uintptr_t)t;                             /* r0 / 레지스터 r0 */
    sp[5] = (uint32_t)(uintptr_t)thread_return_trap;            /* lr / 링크 레지스터 lr */
    sp[6] = (uint32_t)(uintptr_t)kw_thread_trampoline & ~1u;    /* pc / 프로그램 카운터 pc */
    sp[7] = 0x01000000u;                                        /* xpsr: Thumb / xpsr은 Thumb 상태다. */
#if KW_CFG_FPU
    *--sp = 0xFFFFFFFDu;                                        /* EXC_RETURN: thread, PSP, no FP frame
                                                                 * EXC_RETURN은 스레드 모드, PSP 사용, FP 프레임 없음이다. */
#endif
    for (i = 0; i < 8; i++)
        *--sp = 0;                                              /* r11..r4 / r11부터 r4까지 */
    return sp;
}

#if defined(kw_board_time_us32) && KW_ARM_SYSTICK && !KW_CFG_TICKLESS
static uint32_t tick_base_us;    /* written only on the tick CPU / 전역 틱 담당 코어만 쓴다 */
#endif

KW_USED uint32_t *kw_arm_start_prepare(void)
{
    uint32_t core = kw_arch_core_id();

    kw_soc_core_init();
    SCB_SHPR3 |= 0xFFFF0000u;           /* PendSV, SysTick: lowest urgency, before either can fire
                                         * PendSV와 SysTick이 발생하기 전에 둘 다 우선순위를 가장 낮게 설정한다. */
#if !KW_ARM_V6M
    SCB_CCR |= 1u << 9;                 /* STKALIGN: SP is a multiple of 8 in every handler. An early Cortex-M3 leaves
                                         * reset without it
                                         * STKALIGN을 켜 모든 핸들러에서 SP가 8의 배수가 되게 한다. 초기 Cortex-M3은 리셋 직후
                                         * 이 비트가 꺼져 있다. */
    SCB_SHCSR |= 7u << 16;              /* MemManage, BusFault, UsageFault: exceptions of their own
                                         * MemManage, BusFault, UsageFault를 각각 별도 예외로 처리한다. */
    DEMCR |= 1u << 24;                  /* TRCENA / TRCENA 비트 */
    if (!(DWT_CTRL & (1u << 25)))       /* NOCYCCNT clear: there is a cycle counter / NOCYCCNT가 0이므로 사이클 카운터가 있다. */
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
#if defined(kw_board_time_us32) && !KW_CFG_TICKLESS
    if (core == KW_CFG_TICK_CORE)
        tick_base_us = kw_board_time_us32();
#endif
    SYST_RVR = KW_CFG_CPU_HZ / KW_CFG_TICK_HZ - 1u;
    SYST_CVR = 0;
    SYST_CSR = 7u;                      /* core clock, interrupt, enabled / 코어 클록을 쓰고 인터럽트와 동작을 활성화한다. */
#endif
    return &kw_arm_istack[core][(KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG) / 4];
}

KW_USED uint32_t *kw_arm_hstack_top(void)
{
    return (uint32_t *)(void *)(kw_arch_hstack[kw_arch_core_id()] + KW_CFG_HANDLER_STACK_SIZE);
}

#if KW_ARM_SYSTICK
void SysTick_Handler(void);
KW_USED void SysTick_Handler(void)
{
#if defined(kw_board_time_us32) && !KW_CFG_TICKLESS
    /* A descheduled vCPU can miss several ticks. Retain the partial period and advance time
     * once for all missed periods. Service the local scheduler only for the current interrupt.
     * vCPU가 실행되지 않는 동안 여러 틱이 밀릴 수 있다. 남은 시간은 보존하고 밀린 틱은 한꺼번에
     * 반영한다. 로컬 스케줄러는 현재 인터럽트에 대해서만 실행한다. */
    if (kw_arch_core_id() == KW_CFG_TICK_CORE) {
        uint32_t period = 1000000u / KW_CFG_TICK_HZ;
        uint32_t elapsed = (kw_board_time_us32() - tick_base_us) / period;

        if (!elapsed)
            return;
        tick_base_us += elapsed * period;
        if (elapsed > 1u)
            kw_tick_advance(elapsed - 1u);
    }
#endif
    kw_tick_isr();
}
#endif

void kw_arch_idle(void)
{
#if KW_CFG_TICKLESS && KW_ARM_SYSTICK
    /* PRIMASK does not prevent the wake-up; the interrupt is taken after the tick runs again.
     * PRIMASK가 깨우기를 막지는 않는다. 틱이 다시 동작하면 인터럽트를 처리한다. */
    __asm volatile("cpsid i" : : : "memory");
    SYST_CSR = 0;
#if KW_CFG_LOG_LEVEL > 0
    kw_log_kick();                      /* masked: no handler can store a record between this look and the sleep
                                         * 마스킹했으므로 확인 후 잠들기 전까지 핸들러가 기록을 저장할 수 없다. */
#endif
    __asm volatile("dsb sy\n wfi" : : : "memory");
    SYST_CVR = 0;
    SYST_CSR = 7u;
    __asm volatile("cpsie i\n isb" : : : "memory");
#else
    __asm volatile("dsb sy\n wfi" : : : "memory");
#endif
}

#ifdef kw_board_time_us32
uint64_t kw_arch_time_us(void) { return kw_board_time_us(); }
#else
/* No 64-bit division: KW_CFG_TICK_HZ divides 1000000 (kw_config.h).
 * KW_CFG_TICK_HZ로 1000000이 나누어떨어져 64비트 나눗셈이 필요 없다(kw_config.h). */
uint64_t kw_arch_time_us(void) { return kw_tick_get() * (1000000u / KW_CFG_TICK_HZ); }
#endif
