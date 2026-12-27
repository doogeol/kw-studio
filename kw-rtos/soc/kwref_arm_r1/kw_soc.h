/* TEMPORARY, an example: silicon revision r1 of the placeholder SoC. Only its differences.
 * 임시 SoC의 실리콘 리비전 r1 예제다. 차이만 적었다. */
#ifndef KW_SOC_KWREF_ARM_R1_H
#define KW_SOC_KWREF_ARM_R1_H

#include <kwref_arm/kw_soc.h>

#undef  KW_SOC_ERRATUM_IPI_CLEAR
#define KW_SOC_ERRATUM_IPI_CLEAR 1      /* revisions: r1. Invented: one write does not always clear an IPI */

#endif /* KW_SOC_KWREF_ARM_R1_H / KW_SOC_KWREF_ARM_R1_H 헤더 가드 */
