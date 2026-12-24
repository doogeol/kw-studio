/* PLACEHOLDER silicon revision of "kwc1": same identity (a revision has no chip id of its own, contract 9.2), one
 * erratum. The inherited sources of the base see the number below, because they include <chip.h>. */
#ifndef KW_CHIP_KWC1_R1_H
#define KW_CHIP_KWC1_R1_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ERRATUM_PLL_SLOW_LOCK
#define KW_CHIP_ERRATUM_PLL_SLOW_LOCK 1
#endif
