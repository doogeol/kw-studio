/* TEMPORARY template SoC of the Arm reference boards. There is no chip behind it: every address and number is a
 * PLACEHOLDER. Included as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h describes the hooks.
 *
 * Every hook is a macro, so that the kw_soc.h of a derived SoC, which starts with #include <kwref_arm/kw_soc.h>, can
 * #undef it and define its own. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H

/* The block of the devicetree node labelled "ipi": a derived chip that moves it changes its soc.dtsi only. */
#ifdef KW_DT_IPI_REG_BASE
#define KW_SOC_CTRL_BASE          KW_DT_IPI_REG_BASE
#else
#define KW_SOC_CTRL_BASE          0x4000b000    /* sets without a devicetree, which are only compiled: any number */
#endif
/* TEMPORARY, all six: invented registers. */
#define KW_SOC_CORE_ID_ADDR       (KW_SOC_CTRL_BASE + 0x00)     /* number of the reading core */
#define KW_SOC_IPI_SET_ADDR       (KW_SOC_CTRL_BASE + 0x04)     /* write 1 << core: raise its IPI line */
#define KW_SOC_IPI_CLR_ADDR       (KW_SOC_CTRL_BASE + 0x08)     /* write 1 << core: clear it */
#define KW_SOC_CORE_RUN_ADDR      (KW_SOC_CTRL_BASE + 0x0C)     /* write 1 << core: release it from reset */
#define KW_SOC_SYNCLOCK_ADDR      (KW_SOC_CTRL_BASE + 0x10)     /* lock IP: register and behaviour unknown */
#define KW_SOC_REMAP_ADDR         (KW_SOC_CTRL_BASE + 0x14)     /* address of the table to show at address 0 */

/* The core-number register is read only in the reset code (kw_soc_asm.inc). C code takes the number from the stack pointer;
 * a chip with a known register undefines this and defines kw_soc_core_id(). */
#define KW_SOC_CORE_ID_FROM_MSP   1
/* KW_SOC_HAS_GLOBAL_MONITOR, KW_SOC_HAS_MPU, KW_SOC_HAS_SHARED_COUNTER: not defined, because it is not known. */

/* Errata: 0 here, 1 in the kw_soc.h of the silicon revision that has it, or an expression that reads a word set by
 * kw_soc_early_init() when one image serves several revisions. Tested with if (), never #if. */
#define KW_SOC_ERRATUM_IPI_CLEAR  0     /* revisions: r1. Invented: one write does not always clear an IPI */

#ifndef __ASSEMBLER__
#include <stdint.h>
#define KWREF_ARM_REG(addr) (*(volatile uint32_t *)(addr))

#define kw_soc_ipi_send(core) ((void)(KWREF_ARM_REG(KW_SOC_IPI_SET_ADDR) = 1u << (core)))
#define kw_soc_ipi_ack() do { \
        KWREF_ARM_REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_arch_core_id(); \
        if (KW_SOC_ERRATUM_IPI_CLEAR) \
            KWREF_ARM_REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_arch_core_id(); \
    } while (0)

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
#if !KW_CFG_SYNCLOCK_STUB
#error "kwref_arm: the registers of the lock IP are unknown; KW_CFG_SYNCLOCK_STUB=1 builds a placeholder"
#endif
/* STUB: assumes that a read claims the free cell (non-zero) or fails (0) and that a write frees it. */
#define kw_soc_synclock_try(cell, core)     ((void)(cell), (void)(core), KWREF_ARM_REG(KW_SOC_SYNCLOCK_ADDR) != 0u)
#define kw_soc_synclock_release(cell, core) ((void)(cell), (void)(core), (void)(KWREF_ARM_REG(KW_SOC_SYNCLOCK_ADDR) = 0u))
#endif
#endif /* !__ASSEMBLER__ */
#endif /* KW_SOC_KWREF_ARM_H */
