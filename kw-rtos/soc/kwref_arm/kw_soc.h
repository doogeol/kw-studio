/* TEMPORARY template SoC. Every address and interrupt number here is a PLACEHOLDER, not a real device. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H

#include <stdint.h>

#define KW_SOC_CORE_ID_ADDR  0x40000000   /* TEMPORARY: reads the index of the calling core */
#define KW_SOC_IPI_SET_ADDR  0x40000004   /* TEMPORARY: write 1 << core to raise */
#define KW_SOC_IPI_CLR_ADDR  0x40000008   /* TEMPORARY: write 1 << core to clear */
#define KW_SOC_CORE_RUN_ADDR 0x4000000C   /* TEMPORARY: write 1 << core to release */
#define KW_SOC_IPI_LINE      0            /* TEMPORARY: NVIC line of the inter-processor interrupt */

/* Errata: 0 here, 1 in the directory of the silicon revision that has it; an expression that reads a word
 * set by kw_soc_early_init() when one image must serve several revisions. Tested with if (), never #if. */
#define KW_SOC_ERRATUM_IPI_CLEAR 0

void kw_soc_core_init(void);              /* on every core: enable the IPI line of the calling core */
void kw_soc_ipi_isr(void);                /* entry of the IPI line */

#endif /* KW_SOC_KWREF_ARM_H */
