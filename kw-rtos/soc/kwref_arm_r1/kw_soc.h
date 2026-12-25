/* TEMPORARY, an example: silicon revision r1 of the placeholder SoC. Only its differences. */
#ifndef KW_SOC_KWREF_ARM_R1_H
#define KW_SOC_KWREF_ARM_R1_H

#include <kwref_arm/kw_soc.h>

#undef  KW_SOC_ERRATUM_IPI_CLEAR
#define KW_SOC_ERRATUM_IPI_CLEAR 1      /* revisions: r1. Invented: one write does not always clear an IPI */

#endif /* KW_SOC_KWREF_ARM_R1_H */
