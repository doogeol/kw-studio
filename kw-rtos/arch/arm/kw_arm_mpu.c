/* kw-rtos, Cortex-M: stack guard. 32 read-only bytes near the bottom of the running thread's stack:
 * a push that reaches them faults at once. MPU region 0. */
#include "kw_internal.h"
#include "kw_arm_scs.h"

#if KW_CFG_MPU_STACK_GUARD
void kw_arm_mpu_guard(kw_thread_t *t)           /* from kw_sched_swap(): the exception return replaces ISB */
{
    uint32_t base = (uint32_t)(uintptr_t)(t->stack_base ? t->stack_base : kw_arm_istack[t->last_cpu]);
    uint32_t g = (base + 4u + 31u) & ~31u;      /* first 32-byte block above the magic word */

    MPU_RNR = 0;
    MPU_RASR = 0;                               /* off while base and size do not belong together */
#if KW_ARM_V6M                                  /* smallest region 256 bytes: enable 1 of its 8 sub-regions */
    MPU_RBAR = g & ~255u;
    MPU_RASR = (1u << 28) | (6u << 24) | ((0xFFu & ~(1u << ((g >> 5) & 7u))) << 8) | (7u << 1) | 1u;
#else
    MPU_RBAR = g;
    MPU_RASR = (1u << 28) | (6u << 24) | (4u << 1) | 1u;        /* XN, read-only, 32 bytes, enable */
#endif
}

void kw_arm_mpu_init(uint32_t core)
{
    uint32_t i, n = (MPU_TYPE >> 8) & 0xFFu;

    if (!n)
        kw_fatal_hook(5, NULL);                 /* KW_SOC_HAS_MPU is wrong */
    for (i = 0; i < n; i++) {
        MPU_RNR = i;
        MPU_RASR = 0;
    }
    kw_arm_mpu_guard(&kw_cpu_ptr(core)->idle);
    MPU_CTRL = 5u;                              /* ENABLE, PRIVDEFENA: default map for the rest */
    kw_arm_dsb();
    kw_arm_isb();
}
#endif
