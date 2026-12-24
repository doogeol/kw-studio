/* TEMPORARY template SoC of board ref_rv32. There is no chip behind it: a CLINT and a PLIC with their usual register
 * layout at invented places. Included as <kw_soc.h>, from assembly too: numbers have no suffix.
 * arch/riscv/include/kw_arch_cpu.h describes the hooks.
 *
 * Every hook is a macro, so that the kw_soc.h of a derived SoC, which starts with #include <kwref_rv32/kw_soc.h>, can
 * #undef it and define its own. */
#ifndef KW_SOC_KWREF_RV32_H
#define KW_SOC_KWREF_RV32_H

/* The block of the devicetree node labelled "clint": a derived chip that moves it changes its soc.dtsi only. */
#ifdef KW_DT_CLINT_REG_BASE
#define KW_SOC_CLINT_BASE           KW_DT_CLINT_REG_BASE
#else
#define KW_SOC_CLINT_BASE           0x02000000  /* sets without a devicetree, which are only compiled: any number */
#endif
#define KW_SOC_CLINT_MSIP_BASE      (KW_SOC_CLINT_BASE + 0x0000)
#define KW_SOC_CLINT_MTIMECMP_BASE  (KW_SOC_CLINT_BASE + 0x4000)
#define KW_SOC_CLINT_MTIME_ADDR     (KW_SOC_CLINT_BASE + 0xBFF8)
#define KW_SOC_MTIME_PER_TICK       1024        /* TEMPORARY: the counter would run at 1024 * KW_CFG_TICK_HZ */
#define KW_SOC_MTIME_TICK_SHIFT     10
#define KW_SOC_PLIC_BASE            0x0C000000  /* TEMPORARY: as the node "plic" of soc.dtsi */
#define KW_SOC_MTVEC_ALIGN          64          /* TEMPORARY: a core that always indexes the table may need 256 */
#define kw_soc_hart_index(core)     (core)      /* TEMPORARY */
#define kw_soc_plic_context(core)   (core)      /* TEMPORARY */

/* KW_SOC_HAS_GLOBAL_MONITOR: not defined, because RV32IMC has no atomic instructions. */
#endif /* KW_SOC_KWREF_RV32_H */
