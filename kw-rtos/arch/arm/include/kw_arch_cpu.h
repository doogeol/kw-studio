/* kw-rtos: Arm Cortex-M (ARMv6-M, ARMv7-M, ARMv7E-M) half of kw/kw_arch.h, which includes it and describes every
 * function and constant that the kernel uses. Here: how a Cortex-M does it, and what the files of arch/arm share.
 *
 * Threads run in thread mode, privileged, on PSP; handlers and the boot code of a core run on MSP, which never leaves the
 * handler stack of that core.
 *
 * Of the hooks in kw_soc.h that kw/kw_arch.h describes, a Cortex-M has three of its own:
 *   KW_SOC_CORE_ID_FROM_MSP    Defined as 1 instead of kw_soc_core_id() when no register with the core number is known: the
 *                              number is that of the handler stack in use. KW_CFG_HANDLER_STACK_SIZE is a power of two then.
 *   KW_SOC_HAS_SYSTICK         Defined as 0 if the cores have no SysTick, which is optional in a Cortex-M0 and M0+.
 *   KW_SOC_ERRATUM_<NAME>      A known erratum: 0, 1, or an expression that reads what kw_soc_early_init() has found out.
 *                              Tested with if (), in soc/ and arch/ only. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#ifndef KW_MODULE_BUILD                 /* a module sees the CPU, not the SoC */
#include <kw_soc.h>
#endif

#if defined(__ARM_ARCH_6M__)
#define KW_ARM_V6M 1
#define KW_ARM_PRIO_BITS 2
#elif defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__)
#define KW_ARM_V6M 0
#define KW_ARM_PRIO_BITS KW_DT_IRQ_PRIO_BITS
#else
#error "arch/arm supports ARMv6-M, ARMv7-M and ARMv7E-M"
#endif
/* No compiler macro tells a Cortex-M7 from a Cortex-M4. */
#if defined(__ARM_ARCH_7EM__) && KW_CPU_KIND != KW_CPU_KIND_CM4 && KW_CPU_KIND != KW_CPU_KIND_CM4F
#define KW_ARM_M7 1
#else
#define KW_ARM_M7 0
#endif

#ifndef KW_MODULE_BUILD
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && KW_CFG_NUM_CORES > 1 && !defined(KW_SOC_HAS_GLOBAL_MONITOR)
#error "KW_ATOMIC_NATIVE on several cores needs a global exclusive monitor (KW_SOC_HAS_GLOBAL_MONITOR in kw_soc.h)"
#endif
#if !KW_CFG_SMP_BARRIER && KW_ARM_M7
#error "KW_CFG_SMP_BARRIER=0 is for Cortex-M0, M0+, M3 and M4"
#endif
#if KW_CFG_TICKLESS && !defined(KW_SOC_HAS_SHARED_COUNTER)
#error "KW_CFG_TICKLESS=1 needs a free-running counter that all cores share (KW_SOC_HAS_SHARED_COUNTER in kw_soc.h)"
#endif
/* SysTick makes the tick, unless a timer of the chip does: one that calls kw_tick_isr() on every core
 * (KW_CFG_ARM_SYSTICK=0), or the device of /chosen/kw,system-timer (KW_CFG_TICK_FROM_SYSTIMER). */
#ifndef KW_SOC_HAS_SYSTICK
#define KW_SOC_HAS_SYSTICK 1
#endif
#define KW_ARM_SYSTICK (KW_CFG_ARM_SYSTICK && !KW_CFG_TICK_FROM_SYSTIMER)
#if KW_ARM_SYSTICK && !KW_SOC_HAS_SYSTICK
#error "KW_SOC_HAS_SYSTICK=0: the tick needs KW_CFG_TICK_FROM_SYSTIMER=1 and /chosen/kw,system-timer, or KW_CFG_ARM_SYSTICK=0"
#endif
#if KW_CFG_NUM_CORES > 1 && defined(KW_SOC_CORE_ID_FROM_MSP) && (KW_CFG_HANDLER_STACK_SIZE & (KW_CFG_HANDLER_STACK_SIZE - 1))
#error "KW_SOC_CORE_ID_FROM_MSP: KW_CFG_HANDLER_STACK_SIZE must be a power of two"
#endif
#if KW_CFG_MPU_STACK_GUARD && (KW_CPU_KIND == KW_CPU_KIND_CM0 || !defined(KW_SOC_HAS_MPU))
#error "KW_CFG_MPU_STACK_GUARD=1 needs an MPU: a Cortex-M0 has none, elsewhere it is optional (KW_SOC_HAS_MPU in kw_soc.h)"
#endif
#endif /* !KW_MODULE_BUILD */

#define KW_ARCH_STACK_ALIGN      8
/* A switch away from a thread needs up to 72 bytes of its stack, with an FP context 212. The guard lies below that: the least
 * stack is that of an image without guard and KW_ARCH_STACK_GUARD_END more, with an FPU also the word that the alignment of
 * the top to 8 bytes may take. */
#if KW_CFG_FPU && KW_CFG_MPU_STACK_GUARD        /* the guard: 128 bytes, aligned to that (kw_arm_mpu.c) */
#define KW_ARCH_STACK_BASE_ALIGN 128
#define KW_ARCH_STACK_GUARD_END  252
#define KW_ARCH_STACK_MIN_WORDS  136
#elif KW_CFG_FPU
#define KW_ARCH_STACK_MIN_WORDS  72
#elif KW_CFG_MPU_STACK_GUARD                    /* 32 bytes: the default of KW_ARCH_STACK_GUARD_END */
#define KW_ARCH_STACK_MIN_WORDS  48
#else
#define KW_ARCH_STACK_MIN_WORDS  32
#endif
#if KW_CFG_ARM_DCACHE
#define KW_ARCH_CACHE_LINE       32
#else
#define KW_ARCH_CACHE_LINE       0      /* no data cache in use */
#endif
#if KW_ARM_M7
#define KW_ARCH_BUSY_CYCLES_MIN  3      /* lower bound of one turn of kw_arch_busy_wait() */
#else
#define KW_ARCH_BUSY_CYCLES_MIN  8
#endif

#if defined(__ASSEMBLER__) && defined(__ARM_PCS_VFP)
    .eabi_attribute 28, 1       /* Tag_ABI_VFP_args: the build checks the float ABI of every object */
#endif

#ifndef __ASSEMBLER__
/* Not static: the KW_THIN functions of kw/kw.h and kw/kw_atomic.h have external linkage and use these, and C11 6.7.4p3
 * forbids them a static function. always_inline: no copy of the body exists that a linker could miss. */
#define KW_ARM_INLINE inline __attribute__((always_inline))     /* the same text in kw/arch/arm/sysreg.h */

#if KW_CFG_KERNEL_IRQ_PRIO              /* BASEPRI: 0 masks nothing, a larger value masks less */
#define KW_ARCH_KEY_UNMASKED(key) ((key) == 0u || (key) > (uint32_t)KW_CFG_KERNEL_IRQ_PRIO)
#else                                   /* PRIMASK */
#define KW_ARCH_KEY_UNMASKED(key) (((key) & 1u) == 0u)
#endif

KW_ARM_INLINE kw_key_t kw_arch_irq_save(void)
{
    uint32_t key;
#if KW_CFG_KERNEL_IRQ_PRIO              /* basepri_max: a nested save never lowers a stricter mask */
    uint32_t mask = KW_CFG_KERNEL_IRQ_PRIO;
#if KW_CFG_ARM_M7_BASEPRI_ERRATUM       /* raise it with interrupts off, then put PRIMASK back: boot code runs with PRIMASK set */
    uint32_t pm;
    __asm volatile("mrs %0, basepri\n mrs %1, primask\n cpsid i\n msr basepri_max, %2\n msr primask, %1"
                   : "=&r"(key), "=&r"(pm) : "r"(mask) : "memory");
#else
    __asm volatile("mrs %0, basepri\n msr basepri_max, %1" : "=&r"(key) : "r"(mask) : "memory");
#endif
#else
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(key) : : "memory");
#endif
    return key;
}

/* isb: a pended switch (PendSV) is taken before the caller's next instruction. */
KW_ARM_INLINE void kw_arch_irq_restore(kw_key_t key)
{
#if KW_CFG_KERNEL_IRQ_PRIO
    __asm volatile("msr basepri, %0\n isb" : : "r"(key) : "memory");
#else
    __asm volatile("msr primask, %0\n isb" : : "r"(key) : "memory");
#endif
}

/* One stack for handlers per core, block 0 at the lowest address. Boot code of a core runs on its
 * block as well, so MSP never leaves it: KW_SOC_CORE_ID_FROM_MSP relies on that. */
extern uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
#ifdef KW_SOC_CORE_ID_FROM_MSP          /* no known core-number register: the block MSP is in */
KW_ARM_INLINE uint32_t kw_arm_core_id_msp(void)
{
    uint32_t msp;
    __asm volatile("mrs %0, msp" : "=r"(msp));
    return (msp - 1u - (uint32_t)(uintptr_t)kw_arch_hstack) / KW_CFG_HANDLER_STACK_SIZE;   /* a shift */
}
#define kw_arch_core_id() kw_arm_core_id_msp()
#else
#define kw_arch_core_id() kw_soc_core_id()
#endif
#define kw_arch_ipi(core) kw_soc_ipi_send(core)
#endif

KW_ARM_INLINE int kw_arch_in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0;
}
KW_ARM_INLINE void kw_arch_pend_switch(void)
{
    *(volatile uint32_t *)0xE000ED04u = 1u << 28;       /* ICSR.PENDSVSET */
#if KW_ARM_M7                           /* the architecture promises the effect only after DSB (then the ISB of the unmask) */
    __asm volatile("dsb sy" : : : "memory");
#endif
}
KW_ARM_INLINE void kw_arch_cpu_relax(void) { __asm volatile("nop"); }
KW_ARM_INLINE void kw_arch_mb(void) { __asm volatile("dmb sy" : : : "memory"); }
#if KW_CFG_ARM_DCACHE
/* Writes every changed line of the data cache of this core to memory, by set and way; the lines stay valid. What an interrupt
 * writes meanwhile may stay in the cache: call it masked. Any context, fault handlers included. */
void kw_arm_dcache_clean_all(void);
#endif
KW_ARM_INLINE void __attribute__((noreturn)) kw_arch_reset(void)
{
    __asm volatile("cpsid i" : : : "memory");
#if KW_CFG_ARM_DCACHE
    kw_arm_dcache_clean_all();          /* the reset drops what only the cache has: a request, a kept log, a crash record */
#endif
    __asm volatile("dsb sy" : : : "memory");            /* everything written so far is in RAM and in the devices */
    *(volatile uint32_t *)0xE000ED0Cu = 0x05FA0004u;    /* AIRCR: key, SYSRESETREQ */
    __asm volatile("dsb sy" : : : "memory");
    for (;;) { }                        /* the request takes effect some cycles later */
}
#define kw_arch_load(p)     (*(const volatile uint32_t *)(p))
#define kw_arch_store(p, v) ((void)(*(volatile uint32_t *)(p) = (v)))

#if KW_ARM_V6M                          /* no DWT: thread CPU time is not measured */
#define kw_arch_cycles_local() 0u
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { (void)cycles; return 0; }
#else
KW_ARM_INLINE uint32_t kw_arch_cycles_local(void) { return *(volatile uint32_t *)0xE0001004u; }
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles / (KW_CFG_CPU_HZ / 1000000u); }
#endif

#if KW_CFG_TICKLESS
#define kw_arch_clock_ticks()   kw_soc_clock_ticks()
#define kw_arch_alarm_set(tick) kw_soc_alarm_set(tick)
#define kw_arch_clock_skip(n)   ((void)(n))
#endif

#if KW_CFG_MPU_STACK_GUARD
/* Switches the MPU on with nothing but the guard of the idle stack of `core`, the caller. Ends in kw_fatal_hook(5) if the
 * core was built without an MPU. Boot, every core. */
void kw_arm_mpu_init(uint32_t core);
/* Moves the guard to the stack of thread `t`, which runs next on this core. Switch handler or boot. */
void kw_arm_mpu_guard(struct kw_thread *t);
#define KW_ARCH_SWITCH_HOOK(next) kw_arm_mpu_guard(next)
#endif

#if KW_CFG_ARM_DCACHE
void kw_arch_dcache_clean(const void *addr, uint32_t len);
void kw_arch_dcache_invalidate(void *addr, uint32_t len);
#else
static inline void kw_arch_dcache_clean(const void *addr, uint32_t len) { (void)addr; (void)len; }
static inline void kw_arch_dcache_invalidate(void *addr, uint32_t len) { (void)addr; (void)len; }
#endif
#if KW_CFG_ARM_CACHE
/* Invalidates the caches of the calling core and switches on those that the options ask for. Boot, every core. */
void kw_arm_cache_init(void);
void kw_arch_code_sync(const void *addr, uint32_t len);
#else   /* no instruction cache: only the write buffer and the prefetched instructions */
static inline void kw_arch_code_sync(const void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
    __asm volatile("dsb sy\n isb" : : : "memory");
}
#endif

/* Hook of kw_soc.h, optional: register writes that an erratum needs on every core. Boot, every core, before its first
 * interrupt. */
#ifndef kw_soc_core_init
#define kw_soc_core_init() ((void)0)
#endif

/* ---- between the files of arch/arm and arch/common ------------------------------------------------- */
/* The vector table, first in the image: word n belongs to exception n, line n of the NVIC is exception 16 + n. */
extern const uint32_t kw_vectors[];
/* Entry of the image on every core. Core 0 goes on to main(), another core waits for its release. Reset, no stack. */
void kw_reset(void);
/* Where a released core enters this image: `core` is its own number, interrupts are masked, it has no stack. Boot. */
void kw_arch_secondary_entry(uint32_t core);
/* Switches the FPU of the calling core on or off, as KW_CFG_FPU says. ARMv7E-M only. Boot, every core. */
void kw_arm_cpu_init(void);
/* Everything a core needs before it unmasks: priorities, fault exceptions, caches, the line of the inter-processor
 * interrupt, stack guard, tick. Returns the top of its idle stack. Boot, every core, from kw_arch_start(). */
uint32_t *kw_arm_start_prepare(void);
/* Top of the handler stack of the calling core. Boot, from kw_arch_start(). */
uint32_t *kw_arm_hstack_top(void);
/* The stacks of the idle threads. */
extern uint32_t kw_arm_istack[KW_CFG_NUM_CORES][(KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG) / 4];
/* Enables the line of the inter-processor interrupt on the calling core. Boot, every core. */
void kw_arm_irq_init(void);
/* What the fault entries call. `frame`: the 8 registers that the CPU has stacked. `exc_return`: LR of the handler. Returns
 * the EXC_RETURN with which the handler is left, or not at all. Fault handler. */
uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return);
#endif /* !__ASSEMBLER__ */
#endif /* KW_ARCH_CPU_H */
