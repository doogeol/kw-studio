/* Chip "kwc1h", PLACEHOLDER test chip, never a real part: kwc1 with the other eMMC host (chip.cmake), so that both host
 * drivers are built and tested on the smallest CPU. */
#ifndef KW_CHIP_KWC1H_H
#define KW_CHIP_KWC1H_H
#include "../kwc1/chip.h"
#undef  KW_CHIP_ID
#define KW_CHIP_ID        0x4B71              /* 0x4B70..0x4B7F are kept for test chips: contract 9.2 */
#undef  KW_ROM_VERSION
#define KW_ROM_VERSION    0x7F71              /* outside the register of real masks: a test chip gets none */
#endif
