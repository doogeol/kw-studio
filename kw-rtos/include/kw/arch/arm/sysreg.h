/**
 * @file
 * \~english @brief kw-rtos: accessors for the special registers of Cortex-M cores, the ones that are reached with MRS and MSR and
 *           not through a memory address.
 *           For architecture, SoC and board code; drivers must not include this file.
 *
 *           Every function is one or two instructions and always inline. The `set`, `save`, `raise`, `enable` and `disable`
 *           functions are compiler barriers. Unprivileged code reads zero from most of these registers, and its writes are
 *           ignored. A register that the CPU of the build does not have is NOT declared, so its use does not compile (the GNU
 *           assembler would accept "msr basepri" for a Cortex-M0 without a word).
 *
 *           Sources: ARMv6-M Architecture Reference Manual (DDI 0419) B1.4 and B4, ARMv7-M Architecture Reference Manual (DDI
 *           0403) B1.4 and B5.
 * \~korean  @brief kw-rtos에서 메모리 주소 대신 MRS와 MSR로 접근하는 Cortex-M 코어 특수 레지스터용 함수다.
 *           아키텍처, SoC, 보드 코드에서 쓰며 드라이버는 이 파일을 포함하면 안 된다. 모두 명령 한두 개로 항상 인라인된다. `set`,
 *           `save`, `raise`, `enable`, `disable` 함수는 컴파일러 배리어다. 비특권 코드가 이 레지스터 대부분을 읽으면 0이고 쓰기는
 *           무시된다. 빌드 대상 CPU에 없는 레지스터는 선언하지 않아 사용 시 컴파일에 실패한다(GNU 어셈블러는 Cortex-M0에서 "msr
 *           basepri"를 경고 없이 받는다). 출처는 ARMv6-M Architecture Reference Manual(DDI 0419) B1.4와 B4, ARMv7-M Architecture
 *           Reference Manual(DDI 0403) B1.4와 B5다.
 */
#ifndef KW_ARCH_ARM_SYSREG_H
#define KW_ARCH_ARM_SYSREG_H

#include <stdint.h>

#define KW_ARM_INLINE inline __attribute__((always_inline))     /**<
     * \~english @brief as in kw_arch_cpu.h, which says why it is not static
     * \~korean  @brief kw_arch_cpu.h와 같다.
     *           static으로 두지 않는 이유도 그 파일에 있다.
     */

/**
 * \~english @brief 1: the CPU has BASEPRI and FAULTMASK: ARMv7-M and ARMv8-M Mainline.
 *           0: ARMv6-M and ARMv8-M Baseline.
 * \~korean  @brief 1이면 BASEPRI와 FAULTMASK가 있는 ARMv7-M 또는 ARMv8-M Mainline이다.
 *           0이면 ARMv6-M 또는 ARMv8-M Baseline이다.
 */
#if defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__) || defined(__ARM_ARCH_8M_MAIN__)
#define KW_ARM_HAS_BASEPRI 1
#else
#define KW_ARM_HAS_BASEPRI 0
#endif

/* ---- PRIMASK: bit 0 = 1 masks every interrupt with a configurable priority -------------------------
 * PRIMASK의 비트 0이 1이면 우선순위를 설정할 수 있는 모든 인터럽트를 막는다. */
/**
 * \~english @brief Returns PRIMASK: 0 or 1.
 *           Any context.
 * \~korean  @brief PRIMASK 값 0 또는 1을 반환한다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_primask_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, primask" : "=r"(v));
    return v;
}
/**
 * \~english @brief Writes PRIMASK, for example the value that kw_arm_primask_save() returned.
 *           Any context.
 * \~korean  @brief PRIMASK에 값을 쓴다.
 *           예를 들어 kw_arm_primask_save()가 반환한 값을 쓸 수 있다. 모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_primask_set(uint32_t v)
{
    __asm volatile("msr primask, %0" : : "r"(v) : "memory");
}
/**
 * \~english @brief Masks and returns the old value.
 *           An interrupt between the two instructions does no harm: it leaves PRIMASK as it found it. Any context.
 * \~korean  @brief 인터럽트를 막고 이전 값을 반환한다.
 *           두 명령 사이에 인터럽트가 들어와도 PRIMASK를 원래대로 두므로 문제없다. 모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_primask_save(void)
{
    uint32_t v;

    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(v) : : "memory");
    return v;
}
/**
 * \~english @brief Sets and clears PRIMASK.
 *           Any context.
 * \~korean  @brief PRIMASK를 설정하거나 해제한다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_irq_disable(void) { __asm volatile("cpsid i" : : : "memory"); }
KW_ARM_INLINE void kw_arm_irq_enable(void)  { __asm volatile("cpsie i" : : : "memory"); }

#if KW_ARM_HAS_BASEPRI
/* ---- BASEPRI: masks interrupts of this raw priority value and larger ones; 0 = no masking ----------
 * BASEPRI는 우선순위 원시 값이 이 값 이상인 인터럽트를 막는다. 0이면 막지 않는다. */
/**
 * \~english @brief Returns BASEPRI.
 *           Any context.
 * \~korean  @brief BASEPRI를 반환한다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_basepri_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, basepri" : "=r"(v));
    return v;
}
/**
 * \~english @brief Writes BASEPRI.
 *           `v`: raw priority, only the bits that the interrupt controller implements are kept. Any context.
 * \~korean  @brief BASEPRI에 쓴다.
 *           `v`는 우선순위 원시 값으로 인터럽트 컨트롤러가 구현한 비트만 남는다. 모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_basepri_set(uint32_t v)
{
    __asm volatile("msr basepri, %0" : : "r"(v) : "memory");
}
/**
 * \~english @brief Writes BASEPRI only if that makes the mask stricter (BASEPRI_MAX).
 *           Any context.
 * \~korean  @brief 마스크를 더 엄격하게 할 때만 BASEPRI를 쓴다(BASEPRI_MAX).
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_basepri_raise(uint32_t v)
{
    __asm volatile("msr basepri_max, %0" : : "r"(v) : "memory");
}

/* ---- FAULTMASK: bit 0 = 1 masks everything but NMI --------------------------------------------------
 * FAULTMASK의 비트 0이 1이면 NMI를 제외한 모든 예외를 막는다. */
/**
 * \~english @brief Returns FAULTMASK: 0 or 1.
 *           Any context.
 * \~korean  @brief FAULTMASK 값 0 또는 1을 반환한다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_faultmask_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, faultmask" : "=r"(v));
    return v;
}
/**
 * \~english @brief Writes FAULTMASK.
 *           The CPU clears it when a handler other than NMI returns. Any context but NMI and HardFault.
 * \~korean  @brief FAULTMASK에 쓴다.
 *           NMI 외의 핸들러가 복귀하면 CPU가 지운다. NMI와 HardFault를 제외한 모든 문맥에서 쓸 수 있다.
 */
KW_ARM_INLINE void kw_arm_faultmask_set(uint32_t v)
{
    __asm volatile("msr faultmask, %0" : : "r"(v) : "memory");
}
#endif

/* ---- CONTROL ----------------------------------------------------------------------------------------
 * CONTROL 레지스터 */
#define KW_ARM_CONTROL_NPRIV 0x1u       /**<
     * \~english @brief thread mode is unprivileged
     * \~korean  @brief 스레드 모드가 비특권 상태다.
     */
#define KW_ARM_CONTROL_SPSEL 0x2u       /**<
     * \~english @brief thread mode uses the process stack pointer
     * \~korean  @brief 스레드 모드에서 프로세스 스택 포인터를 쓴다.
     */
#define KW_ARM_CONTROL_FPCA  0x4u       /**<
     * \~english @brief the current context has used the FPU
     * \~korean  @brief 현재 문맥에서 FPU를 사용했다.
     */
/**
 * \~english @brief Returns CONTROL, KW_ARM_CONTROL_*.
 *           Any context.
 * \~korean  @brief CONTROL 값(KW_ARM_CONTROL_*)을 반환한다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_control_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, control" : "=r"(v));
    return v;
}
/**
 * \~english @brief Writes CONTROL and executes the ISB that must follow.
 *           Changing SPSEL changes the stack of the caller: for start code and context switches only.
 * \~korean  @brief CONTROL에 쓰고 반드시 뒤따라야 하는 ISB를 실행한다.
 *           SPSEL을 바꾸면 호출자의 스택이 바뀌므로 시작 코드와 문맥 전환에서만 쓴다.
 */
KW_ARM_INLINE void kw_arm_control_set(uint32_t v)
{
    __asm volatile("msr control, %0\n isb" : : "r"(v) : "memory");
}

/* ---- IPSR -------------------------------------------------------------------------------------------
 * IPSR 레지스터 */
/**
 * \~english @brief Returns the number of the exception being handled, 16 + line for an external interrupt; 0 = thread mode.
 *           Any context.
 * \~korean  @brief 처리 중인 예외 번호를 반환한다.
 *           외부 인터럽트는 16 + 라인 번호이고 0은 스레드 모드다. 모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_ipsr_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, ipsr" : "=r"(v));
    return v;
}

/* ---- stack pointers ---------------------------------------------------------------------------------
 * 스택 포인터 */
/**
 * \~english @brief Return and write the main and the process stack pointer.
 *           A new value is a multiple of 8. The stack pointer in use may only be written by code without a stack frame: start
 *           code and context switches.
 * \~korean  @brief 메인 스택 포인터와 프로세스 스택 포인터를 읽고 쓴다.
 *           새 값은 8의 배수다. 사용 중인 스택 포인터는 시작 코드나 문맥 전환처럼 스택 프레임이 없는 코드만 쓸 수 있다.
 */
KW_ARM_INLINE uint32_t kw_arm_msp_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, msp" : "=r"(v));
    return v;
}
KW_ARM_INLINE void kw_arm_msp_set(uint32_t v) { __asm volatile("msr msp, %0" : : "r"(v) : "memory"); }
KW_ARM_INLINE uint32_t kw_arm_psp_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, psp" : "=r"(v));
    return v;
}
KW_ARM_INLINE void kw_arm_psp_set(uint32_t v) { __asm volatile("msr psp, %0" : : "r"(v) : "memory"); }

/* ---- barriers and waiting ---------------------------------------------------------------------------
 * 배리어와 대기 */
/**
 * \~english @brief The instructions behind it are fetched again: after a change of CONTROL, of the MPU or of code.
 *           Any context.
 * \~korean  @brief CONTROL, MPU 또는 코드 변경 후 뒤따르는 명령을 다시 가져온다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_isb(void) { __asm volatile("isb" : : : "memory"); }
/**
 * \~english @brief Nothing behind it executes before all earlier memory accesses are complete.
 *           Any context.
 * \~korean  @brief 앞선 메모리 접근이 모두 끝나야 뒤의 명령이 실행된다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_dsb(void) { __asm volatile("dsb" : : : "memory"); }
/**
 * \~english @brief Orders every earlier memory access before every later one.
 *           Any context.
 * \~korean  @brief 앞선 모든 메모리 접근이 뒤의 모든 접근보다 먼저 일어나도록 순서를 보장한다.
 *           모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_dmb(void) { __asm volatile("dmb" : : : "memory"); }
/**
 * \~english @brief Sleeps until an interrupt is pending, also one that PRIMASK masks; may return early.
 *           Any context.
 * \~korean  @brief PRIMASK가 막은 인터럽트도 포함해 인터럽트가 대기 상태가 될 때까지 잠든다.
 *           일찍 반환할 수도 있다. 모든 문맥에서 호출할 수 있다.
 */
KW_ARM_INLINE void kw_arm_wfi(void) { __asm volatile("wfi" : : : "memory"); }

#endif /* KW_ARCH_ARM_SYSREG_H / KW_ARCH_ARM_SYSREG_H 끝 */
