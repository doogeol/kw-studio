/* kw-rtos port: ARMv7-M (Cortex-M3/M4 without FPU context), GCC/Clang. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#include <stdint.h>
#include "kw/kw_config.h"
#include "kw_board.h"

struct kw_thread;
typedef uint32_t kw_key_t;

#define KW_SCB_ICSR (*(volatile uint32_t *)0xE000ED04u)

static inline __attribute__((always_inline)) kw_key_t kw_arch_irq_save(void)
{
    uint32_t key;
#if KW_CFG_KERNEL_IRQ_PRIO
    uint32_t mask = KW_CFG_KERNEL_IRQ_PRIO;
    __asm volatile("mrs %0, basepri\n msr basepri, %1\n isb"
                   : "=&r"(key) : "r"(mask) : "memory");
#else
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(key) : : "memory");
#endif
    return key;
}

static inline __attribute__((always_inline)) void kw_arch_irq_restore(kw_key_t key)
{
#if KW_CFG_KERNEL_IRQ_PRIO
    __asm volatile("msr basepri, %0\n isb" : : "r"(key) : "memory");
#else
    __asm volatile("msr primask, %0\n isb" : : "r"(key) : "memory");
#endif
}

static inline uint32_t kw_arch_core_id(void) { return kw_board_core_id(); }

static inline int kw_arch_in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0;
}

static inline void kw_arch_pend_switch(void)
{
    KW_SCB_ICSR = 1u << 28;     /* PENDSVSET */
}

static inline void kw_arch_ipi(uint32_t core) { kw_board_ipi_send(core); }
static inline void kw_arch_cpu_relax(void) { __asm volatile("nop"); }
void kw_arch_idle(void);

/* Roughly 4 CPU cycles per iteration; not a precise delay. */
static inline void kw_arch_busy_wait(uint32_t usec)
{
    volatile uint32_t n = (uint32_t)(((uint64_t)usec * KW_CFG_CPU_HZ) / 4000000u);
    while (n--)
        __asm volatile("nop");
}

/* This core's own cycle counter (DWT CYCCNT; reads 0 if the SoC has none). */
static inline uint32_t kw_arch_cycles_local(void)
{
    return *(volatile uint32_t *)0xE0001004u;
}

static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles)
{
    return cycles / (KW_CFG_CPU_HZ / 1000000u);
}

uint64_t kw_arch_time_us(void);

#if KW_CFG_TICKLESS
/* The board supplies a counter all cores share and a one-shot alarm. */
static inline uint64_t kw_arch_clock_ticks(void)
{
    return kw_board_clock_cycles() / (KW_CFG_CLOCK_HZ / KW_CFG_TICK_HZ);
}
static inline void kw_arch_alarm_set(uint64_t tick)
{
    kw_board_alarm_set(tick == ~(uint64_t)0
                       ? ~(uint64_t)0
                       : tick * (KW_CFG_CLOCK_HZ / KW_CFG_TICK_HZ));
}
static inline void kw_arch_clock_skip(uint32_t ticks) { (void)ticks; }
#endif

#if KW_CFG_MPU_STACK_GUARD
void kw_arch_mpu_guard(struct kw_thread *t);
#define KW_ARCH_SWITCH_HOOK(next) kw_arch_mpu_guard(next)
#endif

void *kw_arch_stack_init(struct kw_thread *t, void *stack_top);
void kw_arch_start(struct kw_thread *idle);

#endif /* KW_ARCH_CPU_H */
