/* kw-rtos: Arm Cortex-M (ARMv6-M, ARMv7-M, ARMv7E-M) half of kw/kw_arch.h, which includes it and describes every
 * function and constant that the kernel uses. Here: how a Cortex-M does it, and what the files of arch/arm share.
 *
 * Threads run in thread mode, privileged, on PSP; handlers and the boot code of a core run on MSP, which never leaves the
 * handler stack of that core.
 *
 * Of the hooks in kw_soc.h that kw/kw_arch.h describes, these are specific to Cortex-M:
 *   KW_SOC_CORE_ID_FROM_MSP    Defined as 1 instead of kw_soc_core_id() when no register with the core number is known: the
 *                              number is that of the handler stack in use. KW_CFG_HANDLER_STACK_SIZE is a power of two then.
 *   KW_SOC_HAS_SYSTICK         Defined as 0 if the cores have no SysTick, which is optional in a Cortex-M0 and M0+.
 *   KW_SOC_CONTINUOUS_CYCCNT   Define as 1 only when CYCCNT follows SysTick through sleep without resets.
 *   KW_SOC_ERRATUM_<NAME>      A known erratum: 0, 1, or an expression that reads what kw_soc_early_init() has found out.
 *                              Tested with if (), in soc/ and arch/ only. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#ifndef KW_MODULE_BUILD                 /* a module sees the CPU, not the SoC / 모듈에서는 CPU만 보이고 SoC는 보이지 않는다. */
#include <kw_soc.h>
#if KW_IPI_PACKETS && !defined(__ASSEMBLER__)
#include <kw_ipi_mailbox.h>
#endif
#if KW_CFG_IRQ_AFFINITY && KW_CFG_NUM_CORES > 1 && !defined(__ASSEMBLER__)
#include <kw_irq_affinity.h>
#endif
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
/**
 * \~english @brief No compiler macro tells a Cortex-M7 from a Cortex-M4.
 * \~korean  @brief Cortex-M7과 Cortex-M4를 구분하는 컴파일러 매크로는 없다.
 */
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
/**
 * \~english @brief SysTick makes the tick, unless a timer of the chip does: one that calls kw_tick_isr() on every core
 *           (KW_CFG_ARM_SYSTICK=0), or the device of /chosen/kw,system-timer (KW_CFG_TICK_FROM_SYSTIMER).
 * \~korean  @brief 칩 타이머가 tick을 만들지 않으면 SysTick이 만든다.
 *           칩 타이머는 모든 코어에서 kw_tick_isr()을 호출하는 타이머(KW_CFG_ARM_SYSTICK=0) 또는 /chosen/kw,system-timer의
 *           장치(KW_CFG_TICK_FROM_SYSTIMER)다.
 */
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
#endif /* !KW_MODULE_BUILD / KW_MODULE_BUILD가 아닌 경우 */

#define KW_ARCH_STACK_ALIGN      8
/**
 * \~english @brief A switch away from a thread needs up to 72 bytes of its stack, with an FP context 212.
 *           The guard lies below that: the least stack is that of an image without guard and KW_ARCH_STACK_GUARD_END more, with
 *           an FPU also the word that the alignment of the top to 8 bytes may take.
 * \~korean  @brief 스레드에서 전환해 나갈 때 스택을 최대 72바이트, FP 문맥이 있으면 212바이트 쓴다.
 *           가드는 그 아래에 둔다. 최소 스택 크기는 가드 없는 이미지보다 KW_ARCH_STACK_GUARD_END만큼 더 크다. FPU가 있으면 스택
 *           상단을 8바이트 경계에 맞출 때 필요할 수 있는 한 워드도 더한다.
 */
#if KW_CFG_FPU && KW_CFG_MPU_STACK_GUARD        /* the guard: 128 bytes, aligned to that (kw_arm_mpu.c)
                                                 * 가드는 128바이트이며 128바이트 경계에 맞춘다(kw_arm_mpu.c). */
#define KW_ARCH_STACK_BASE_ALIGN 128
#define KW_ARCH_STACK_GUARD_END  252
#define KW_ARCH_STACK_MIN_WORDS  136
#elif KW_CFG_FPU
#define KW_ARCH_STACK_MIN_WORDS  72
#elif KW_CFG_MPU_STACK_GUARD                    /* 32 bytes: the default of KW_ARCH_STACK_GUARD_END
                                                 * 32바이트는 KW_ARCH_STACK_GUARD_END의 기본값이다. */
#define KW_ARCH_STACK_MIN_WORDS  48
#else
#define KW_ARCH_STACK_MIN_WORDS  32
#endif
#if KW_CFG_ARM_DCACHE
#define KW_ARCH_CACHE_LINE       32
#else
#define KW_ARCH_CACHE_LINE       0      /**<
     * \~english @brief no data cache in use
     * \~korean  @brief 데이터 캐시를 쓰지 않는다.
     */
#endif
#if KW_ARM_M7
#define KW_ARCH_BUSY_CYCLES_MIN  3      /**<
     * \~english @brief lower bound of one turn of kw_arch_busy_wait()
     * \~korean  @brief kw_arch_busy_wait() 한 번 반복의 하한
     */
#else
#define KW_ARCH_BUSY_CYCLES_MIN  8
#endif

#if defined(__ASSEMBLER__) && defined(__ARM_PCS_VFP)
    .eabi_attribute 28, 1       /* Tag_ABI_VFP_args: the build checks the float ABI of every object
                                 * Tag_ABI_VFP_args로 빌드 시 모든 오브젝트의 부동소수점 ABI를 검사한다. */
#endif

#ifndef __ASSEMBLER__
/**
 * \~english @brief Not static: the KW_THIN functions of kw/kw.h and kw/kw_atomic.h have external linkage and use these, and C11
 *           6.7.4p3 forbids them a static function.
 *           always_inline: no copy of the body exists that a linker could miss.
 * \~korean  @brief kw/kw.h와 kw/kw_atomic.h의 KW_THIN 함수가 외부 연결을 갖고 이 함수들을 쓰는데 C11 6.7.4p3이 이때 static 함수
 *           사용을 금지하므로 static으로 두지 않는다.
 *           always_inline을 쓰면 링커가 놓칠 수 있는 본문 사본이 생기지 않는다.
 */
#define KW_ARM_INLINE inline __attribute__((always_inline))     /**<
     * \~english @brief the same text in kw/arch/arm/sysreg.h
     * \~korean  @brief kw/arch/arm/sysreg.h에도 같은 내용이 있다.
     */

#if KW_CFG_KERNEL_IRQ_PRIO              /* BASEPRI: 0 masks nothing, a larger value masks less
                                         * BASEPRI가 0이면 아무것도 막지 않고 값이 클수록 덜 막는다. */
#define KW_ARCH_KEY_UNMASKED(key) ((key) == 0u || (key) > (uint32_t)KW_CFG_KERNEL_IRQ_PRIO)
#else                                   /* PRIMASK / PRIMASK 레지스터 */
#define KW_ARCH_KEY_UNMASKED(key) (((key) & 1u) == 0u)
#endif

KW_ARM_INLINE kw_key_t kw_arch_irq_save(void)
{
    uint32_t key;
#if KW_CFG_KERNEL_IRQ_PRIO              /* basepri_max: a nested save never lowers a stricter mask
                                         * basepri_max로 중첩 저장 시 기존의 더 엄격한 마스크가 약해지지 않게 한다. */
    uint32_t mask = KW_CFG_KERNEL_IRQ_PRIO;
#if KW_CFG_ARM_M7_BASEPRI_ERRATUM       /* raise it with interrupts off, then put PRIMASK back: boot code runs with PRIMASK set
                                         * 인터럽트를 끈 채 값을 높이고 PRIMASK를 복원한다. 부트 코드는 PRIMASK가 설정된 상태로
                                         * 실행된다. */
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

/**
 * \~english @brief isb: a pended switch (PendSV) is taken before the caller's next instruction.
 * \~korean  @brief isb로 호출자의 다음 명령 전에 대기 중인 전환(PendSV)을 처리한다.
 */
KW_ARM_INLINE void kw_arch_irq_restore(kw_key_t key)
{
#if KW_CFG_KERNEL_IRQ_PRIO
    __asm volatile("msr basepri, %0\n isb" : : "r"(key) : "memory");
#else
    __asm volatile("msr primask, %0\n isb" : : "r"(key) : "memory");
#endif
}

/**
 * \~english @brief One stack for handlers per core, block 0 at the lowest address.
 *           Boot code of a core runs on its block as well, so MSP never leaves it: KW_SOC_CORE_ID_FROM_MSP relies on that.
 * \~korean  @brief 코어당 핸들러 스택 하나를 쓰며 블록 0이 가장 낮은 주소에 있다.
 *           코어의 부트 코드도 자기 블록에서 실행하므로 MSP는 그 안에 머문다. KW_SOC_CORE_ID_FROM_MSP는 이 성질에 의존한다.
 */
extern uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
#ifdef KW_SOC_CORE_ID_FROM_MSP          /* no known core-number register: the block MSP is in
                                         * 코어 번호 레지스터를 모르므로 MSP가 속한 블록을 쓴다. */
KW_ARM_INLINE uint32_t kw_arm_core_id_msp(void)
{
    uint32_t msp;
    __asm volatile("mrs %0, msp" : "=r"(msp));
    return (msp - 1u - (uint32_t)(uintptr_t)kw_arch_hstack) / KW_CFG_HANDLER_STACK_SIZE;   /**<
         * \~english @brief a shift
         * \~korean  @brief 시프트 연산
         */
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
#if !defined(KW_MODULE_BUILD) && KW_ARM_SYSTICK && !KW_CFG_TICKLESS
#ifdef kw_board_time_us32
#define KW_ARCH_TICK_STAMP() kw_board_time_us32()
#define KW_ARCH_TICK_PERIOD (1000000u / KW_CFG_TICK_HZ)
#elif !KW_ARM_V6M && defined(KW_SOC_CONTINUOUS_CYCCNT) && KW_SOC_CONTINUOUS_CYCCNT
#define KW_ARCH_TICK_STAMP() kw_arch_cycles_local()
#define KW_ARCH_TICK_PERIOD (KW_CFG_CPU_HZ / KW_CFG_TICK_HZ)
#endif
#endif

#if !defined(KW_MODULE_BUILD) && KW_ARM_SYSTICK && (KW_CFG_TIME_SLICE_TICKS > 0 || KW_CFG_TICK_HZ >= 500)
/* SysTick and PendSV have equal priority. A tick pending at exception return
 * will run before the first instruction of the new thread.
 * SysTick과 PendSV의 우선순위가 같다. 복귀 시 대기 중인 틱은 새 스레드보다 먼저 실행된다. */
#define KW_ARCH_TICK_PENDING() ((*(volatile uint32_t *)0xE000ED04u >> 26) & 1u)
#endif
KW_ARM_INLINE void kw_arch_pend_switch(void)
{
    *(volatile uint32_t *)0xE000ED04u = 1u << 28;       /**<
         * \~english @brief ICSR.PENDSVSET
         * \~korean  @brief ICSR.PENDSVSET 비트
         */
#if KW_ARM_M7                           /* the architecture promises the effect only after DSB (then the ISB of the unmask)
                                         * 아키텍처는 DSB 이후에만 효과를 보장한다. 그 뒤 마스크를 풀 때 ISB를 실행한다. */
    __asm volatile("dsb sy" : : : "memory");
#endif
}
/**
 * \~english @brief yield: does what nop does on a Cortex-M, in the same size and time.
 *           An emulator that runs all cores in one thread goes on with the next core here instead of waiting for nothing.
 * \~korean  @brief yield 명령이다. Cortex-M에서는 nop과 동작, 크기, 시간이 같다.
 *           모든 코어를 스레드 하나로 실행하는 에뮬레이터는 여기서 헛되이 기다리지 않고 다음 코어로 넘어간다.
 */
KW_ARM_INLINE void kw_arch_cpu_relax(void) { __asm volatile("yield"); }
KW_ARM_INLINE void kw_arch_mb(void) { __asm volatile("dmb sy" : : : "memory"); }
#if KW_CFG_ARM_DCACHE
/**
 * \~english @brief Writes every changed line of the data cache of this core to memory, by set and way; the lines stay valid.
 *           What an interrupt writes meanwhile may stay in the cache: call it masked. Any context, fault handlers included.
 * \~korean  @brief 이 코어의 데이터 캐시에서 변경된 모든 라인을 세트와 웨이별로 메모리에 쓴다.
 *           라인은 유효한 상태로 남는다. 도중에 인터럽트가 쓴 내용은 캐시에 남을 수 있으므로 인터럽트를 막고 호출한다. fault
 *           핸들러를 포함한 모든 문맥에서 쓸 수 있다.
 */
void kw_arm_dcache_clean_all(void);
#endif
KW_ARM_INLINE void __attribute__((noreturn)) kw_arch_reset(void)
{
    __asm volatile("cpsid i" : : : "memory");
#if KW_CFG_ARM_DCACHE
    kw_arm_dcache_clean_all();          /**<
         * \~english @brief the reset drops what only the cache has: a request, a kept log, a crash record
         * \~korean  @brief 캐시에만 있는 요청, 보존 로그, 크래시 기록은 리셋하면 사라진다.
         */
#endif
    __asm volatile("dsb sy" : : : "memory");            /**<
         * \~english @brief everything written so far is in RAM and in the devices
         * \~korean  @brief 지금까지 쓴 내용이 모두 RAM과 장치에 반영됐다.
         */
    *(volatile uint32_t *)0xE000ED0Cu = 0x05FA0004u;    /**<
         * \~english @brief AIRCR: key, SYSRESETREQ
         * \~korean  @brief AIRCR의 키와 SYSRESETREQ
         */
    __asm volatile("dsb sy" : : : "memory");
    for (;;) { }                        /* the request takes effect some cycles later / 요청은 몇 사이클 뒤에 적용된다. */
}
#define kw_arch_load(p)     (*(const volatile uint32_t *)(p))
#define kw_arch_store(p, v) ((void)(*(volatile uint32_t *)(p) = (v)))

#if KW_ARM_V6M                          /* no DWT: thread CPU time is not measured
                                         * DWT가 없어 스레드의 CPU 시간을 측정하지 않는다. */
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
/**
 * \~english @brief Switches the MPU on with nothing but the guard of the idle stack of `core`, the caller.
 *           Ends in kw_fatal_hook(5) if the core was built without an MPU. Boot, every core.
 * \~korean  @brief 호출 코어 `core`의 유휴 스택 가드만 설정해 MPU를 켠다.
 *           MPU 없이 제작된 코어이면 kw_fatal_hook(5)으로 끝난다. 부팅할 때 모든 코어에서 호출한다.
 */
void kw_arm_mpu_init(uint32_t core);
/**
 * \~english @brief Moves the guard to the stack of thread `t`, which runs next on this core.
 *           Switch handler or boot.
 * \~korean  @brief 이 코어에서 다음에 실행할 스레드 `t`의 스택으로 가드를 옮긴다.
 *           전환 핸들러나 부팅 시 호출한다.
 */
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
/**
 * \~english @brief Invalidates the caches of the calling core and switches on those that the options ask for.
 *           Boot, every core.
 * \~korean  @brief 호출 코어의 캐시를 무효화하고 옵션에 지정된 캐시를 켠다.
 *           부팅할 때 모든 코어에서 호출한다.
 */
void kw_arm_cache_init(void);
void kw_arch_code_sync(const void *addr, uint32_t len);
#else   /* no instruction cache: only the write buffer and the prefetched instructions
         * 명령 캐시가 없어 쓰기 버퍼와 미리 가져온 명령만 처리한다. */
static inline void kw_arch_code_sync(const void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
    __asm volatile("dsb sy\n isb" : : : "memory");
}
#endif

/**
 * \~english @brief Hook of kw_soc.h, optional: register writes that an erratum needs on every core.
 *           Boot, every core, before its first interrupt.
 * \~korean  @brief kw_soc.h의 선택 훅이다.
 *           정오표에 따라 모든 코어에서 필요한 레지스터 쓰기를 수행한다. 부팅 중 각 코어의 첫 인터럽트 전에 호출한다.
 */
#ifndef kw_soc_core_init
#define kw_soc_core_init() ((void)0)
#endif

/* ---- between the files of arch/arm and arch/common -------------------------------------------------
 * arch/arm과 arch/common 파일 간 공유 항목 */
/**
 * \~english @brief The vector table, first in the image: word n belongs to exception n, line n of the NVIC is exception 16 + n.
 * \~korean  @brief 이미지 맨 앞의 벡터 테이블이다.
 *           워드 n은 예외 n에 해당하며 NVIC 라인 n은 예외 16 + n이다.
 */
extern const uint32_t kw_vectors[];
/**
 * \~english @brief Entry of the image on every core.
 *           Core 0 goes on to main(), another core waits for its release. Reset, no stack.
 * \~korean  @brief 모든 코어의 이미지 진입점이다.
 *           코어 0은 main()으로 가고 다른 코어는 실행 허가를 기다린다. 리셋 직후로 스택이 없다.
 */
void kw_reset(void);
/**
 * \~english @brief Where a released core enters this image: `core` is its own number, interrupts are masked, it has no stack.
 *           Boot.
 * \~korean  @brief 실행 허가를 받은 코어가 이 이미지에 진입하는 곳이다.
 *           `core`는 자기 번호이고 인터럽트는 마스킹됐으며 스택은 없다. 부팅 시 사용한다.
 */
void kw_arch_secondary_entry(uint32_t core);
/**
 * \~english @brief Switches the FPU of the calling core on or off, as KW_CFG_FPU says.
 *           ARMv7E-M only. Boot, every core.
 * \~korean  @brief KW_CFG_FPU에 따라 호출 코어의 FPU를 켜거나 끈다.
 *           ARMv7E-M에서만 부팅할 때 모든 코어가 호출한다.
 */
void kw_arm_cpu_init(void);
/**
 * \~english @brief Everything a core needs before it unmasks: priorities, fault exceptions, caches, the line of the
 *           inter-processor interrupt, stack guard, tick.
 *           Returns the top of its idle stack. Boot, every core, from kw_arch_start().
 * \~korean  @brief 코어가 인터럽트 마스크를 풀기 전에 우선순위, fault 예외, 캐시, 프로세서 간 인터럽트 라인, 스택 가드, tick을
 *           준비한다.
 *           유휴 스택 상단을 반환한다. 부팅할 때 모든 코어가 kw_arch_start()에서 호출한다.
 */
uint32_t *kw_arm_start_prepare(void);
/**
 * \~english @brief Top of the handler stack of the calling core.
 *           Boot, from kw_arch_start().
 * \~korean  @brief 호출 코어의 핸들러 스택 상단이다.
 *           부팅할 때 kw_arch_start()에서 사용한다.
 */
uint32_t *kw_arm_hstack_top(void);
/**
 * \~english @brief The stacks of the idle threads.
 * \~korean  @brief 유휴 스레드의 스택
 */
extern uint32_t kw_arm_istack[KW_CFG_NUM_CORES][(KW_CFG_IDLE_STACK_SIZE + KW_IDLE_STACK_LOG) / 4];
/**
 * \~english @brief Enables the line of the inter-processor interrupt on the calling core.
 *           Boot, every core.
 * \~korean  @brief 호출 코어의 프로세서 간 인터럽트 라인을 켠다.
 *           부팅할 때 모든 코어에서 호출한다.
 */
void kw_arm_irq_init(void);
/**
 * \~english @brief What the fault entries call.
 *           `frame`: the 8 registers that the CPU has stacked. `exc_return`: LR of the handler. Returns the EXC_RETURN with which
 *           the handler is left, or not at all. Fault handler.
 * \~korean  @brief fault 진입 코드가 호출한다.
 *           `frame`은 CPU가 스택에 저장한 레지스터 8개고 `exc_return`은 핸들러의 LR이다. 핸들러를 빠져나갈 때 쓸 EXC_RETURN을
 *           반환하거나 아예 돌아오지 않는다. fault 핸들러에서 쓴다.
 */
uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return);
#endif /* !__ASSEMBLER__ / __ASSEMBLER__가 아닌 경우 */
#endif /* KW_ARCH_CPU_H / KW_ARCH_CPU_H 끝 */
