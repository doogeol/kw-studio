/* kw-rtos: accessors for the special registers of Cortex-M cores, the ones that are reached with MRS and MSR and not
 * through a memory address. For architecture, SoC and board code; drivers must not include this file.
 *
 * Every function is one or two instructions and always inline. The `set`, `save`, `raise`, `enable` and `disable`
 * functions are compiler barriers. Unprivileged code reads zero from most of these registers, and its writes are
 * ignored. A register that the CPU of the build does not have is NOT declared, so its use does not compile (the GNU
 * assembler would accept "msr basepri" for a Cortex-M0 without a word).
 *
 * Sources: ARMv6-M Architecture Reference Manual (DDI 0419) B1.4 and B4, ARMv7-M Architecture Reference Manual
 * (DDI 0403) B1.4 and B5. */
#ifndef KW_ARCH_ARM_SYSREG_H
#define KW_ARCH_ARM_SYSREG_H

#include <stdint.h>

#define KW_ARM_INLINE inline __attribute__((always_inline))     /* as in kw_arch_cpu.h, which says why it is not static */

/* 1: the CPU has BASEPRI and FAULTMASK: ARMv7-M and ARMv8-M Mainline. 0: ARMv6-M and ARMv8-M Baseline. */
#if defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__) || defined(__ARM_ARCH_8M_MAIN__)
#define KW_ARM_HAS_BASEPRI 1
#else
#define KW_ARM_HAS_BASEPRI 0
#endif

/* ---- PRIMASK: bit 0 = 1 masks every interrupt with a configurable priority ------------------------- */
/* Returns PRIMASK: 0 or 1. Any context. */
KW_ARM_INLINE uint32_t kw_arm_primask_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, primask" : "=r"(v));
    return v;
}
/* Writes PRIMASK, for example the value that kw_arm_primask_save() returned. Any context. */
KW_ARM_INLINE void kw_arm_primask_set(uint32_t v)
{
    __asm volatile("msr primask, %0" : : "r"(v) : "memory");
}
/* Masks and returns the old value. An interrupt between the two instructions does no harm: it leaves PRIMASK as it
 * found it. Any context. */
KW_ARM_INLINE uint32_t kw_arm_primask_save(void)
{
    uint32_t v;

    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(v) : : "memory");
    return v;
}
/* Sets and clears PRIMASK. Any context. */
KW_ARM_INLINE void kw_arm_irq_disable(void) { __asm volatile("cpsid i" : : : "memory"); }
KW_ARM_INLINE void kw_arm_irq_enable(void)  { __asm volatile("cpsie i" : : : "memory"); }

#if KW_ARM_HAS_BASEPRI
/* ---- BASEPRI: masks interrupts of this raw priority value and larger ones; 0 = no masking ---------- */
/* Returns BASEPRI. Any context. */
KW_ARM_INLINE uint32_t kw_arm_basepri_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, basepri" : "=r"(v));
    return v;
}
/* Writes BASEPRI. `v`: raw priority, only the bits that the interrupt controller implements are kept. Any context. */
KW_ARM_INLINE void kw_arm_basepri_set(uint32_t v)
{
    __asm volatile("msr basepri, %0" : : "r"(v) : "memory");
}
/* Writes BASEPRI only if that makes the mask stricter (BASEPRI_MAX). Any context. */
KW_ARM_INLINE void kw_arm_basepri_raise(uint32_t v)
{
    __asm volatile("msr basepri_max, %0" : : "r"(v) : "memory");
}

/* ---- FAULTMASK: bit 0 = 1 masks everything but NMI -------------------------------------------------- */
/* Returns FAULTMASK: 0 or 1. Any context. */
KW_ARM_INLINE uint32_t kw_arm_faultmask_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, faultmask" : "=r"(v));
    return v;
}
/* Writes FAULTMASK. The CPU clears it when a handler other than NMI returns. Any context but NMI and HardFault. */
KW_ARM_INLINE void kw_arm_faultmask_set(uint32_t v)
{
    __asm volatile("msr faultmask, %0" : : "r"(v) : "memory");
}
#endif

/* ---- CONTROL ---------------------------------------------------------------------------------------- */
#define KW_ARM_CONTROL_NPRIV 0x1u       /* thread mode is unprivileged */
#define KW_ARM_CONTROL_SPSEL 0x2u       /* thread mode uses the process stack pointer */
#define KW_ARM_CONTROL_FPCA  0x4u       /* the current context has used the FPU */
/* Returns CONTROL, KW_ARM_CONTROL_*. Any context. */
KW_ARM_INLINE uint32_t kw_arm_control_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, control" : "=r"(v));
    return v;
}
/* Writes CONTROL and executes the ISB that must follow. Changing SPSEL changes the stack of the caller: for start code
 * and context switches only. */
KW_ARM_INLINE void kw_arm_control_set(uint32_t v)
{
    __asm volatile("msr control, %0\n isb" : : "r"(v) : "memory");
}

/* ---- IPSR ------------------------------------------------------------------------------------------- */
/* Returns the number of the exception being handled, 16 + line for an external interrupt; 0 = thread mode. Any
 * context. */
KW_ARM_INLINE uint32_t kw_arm_ipsr_get(void)
{
    uint32_t v;

    __asm volatile("mrs %0, ipsr" : "=r"(v));
    return v;
}

/* ---- stack pointers --------------------------------------------------------------------------------- */
/* Return and write the main and the process stack pointer. A new value is a multiple of 8. The stack pointer in use may
 * only be written by code without a stack frame: start code and context switches. */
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

/* ---- barriers and waiting --------------------------------------------------------------------------- */
/* The instructions behind it are fetched again: after a change of CONTROL, of the MPU or of code. Any context. */
KW_ARM_INLINE void kw_arm_isb(void) { __asm volatile("isb" : : : "memory"); }
/* Nothing behind it executes before all earlier memory accesses are complete. Any context. */
KW_ARM_INLINE void kw_arm_dsb(void) { __asm volatile("dsb" : : : "memory"); }
/* Orders every earlier memory access before every later one. Any context. */
KW_ARM_INLINE void kw_arm_dmb(void) { __asm volatile("dmb" : : : "memory"); }
/* Sleeps until an interrupt is pending, also one that PRIMASK masks; may return early. Any context. */
KW_ARM_INLINE void kw_arm_wfi(void) { __asm volatile("wfi" : : : "memory"); }

#endif /* KW_ARCH_ARM_SYSREG_H */
