/* kw-rtos, Cortex-M: stack guard. 32 read-only bytes near the bottom of the running thread's stack:
 * a push that reaches them faults at once. MPU region 0.
 *
 * With an FPU 128 bytes: the CPU stacks 104 bytes for a thread with an FP context, but writes only the lowest 32 of them
 * and leaves the rest open (lazy stacking), so it would step over a guard of 32 bytes and write below the stack. A region
 * is aligned to its size: a stack that is aligned to 128 bytes loses no more than these. The idle thread has no FP
 * context. */
#include "kw_internal.h"
#include "kw_arm_scs.h"

#if KW_CFG_MPU_STACK_GUARD
/* RASR: XN, AP = read-only, and the memory type that the default map gives the RAM below the region: Normal, write-back,
 * not shareable. With the type bits left 0 it would be Strongly-ordered, and a Cortex-M7 would read the RAM past the data
 * cache: the magic word and the fill pattern that kw_thread_create() wrote can still be in the cache only. */
#if KW_ARM_V6M
#define READ_ONLY ((1u << 28) | (6u << 24) | (3u << 16))                /* C, B; TEX does not exist */
#else
#define READ_ONLY ((1u << 28) | (6u << 24) | (1u << 19) | (3u << 16))   /* TEX = 1, C, B: write-allocate */
#endif

void kw_arm_mpu_guard(kw_thread_t *t)           /* from kw_sched_swap(): the exception return replaces ISB */
{
    uint32_t base = (uint32_t)(uintptr_t)(t->stack_base ? t->stack_base : kw_arm_istack[t->last_cpu]);
    uint32_t g = (base + 4u + 31u) & ~31u;      /* first 32-byte block above the magic word */
#if KW_ARM_V6M                                  /* smallest region 256 bytes: enable 1 of its 8 sub-regions */
    uint32_t size = 7u << 1 | (0xFFu & ~(1u << ((g >> 5) & 7u))) << 8;

    g &= ~255u;
#else
    uint32_t size = 4u << 1;                    /* 2^(4 + 1) bytes */

#if KW_CFG_FPU
    if (t->stack_base) {
        g = (base + 127u) & ~127u;              /* the magic word may lie in it: it is only read */
        size = 6u << 1;
    }
#endif
#endif
    MPU_RNR = 0;
    MPU_RASR = 0;                               /* off while base and size do not belong together */
    MPU_RBAR = g;
    MPU_RASR = READ_ONLY | size | 1u;           /* enable */
#if KW_ARM_M7                                   /* M0+, M3 and M4 do without (Arm DAI 0321A, 4.17) */
    kw_arm_dsb();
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
