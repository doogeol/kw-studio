/* emu_m0 with Cortex-M0+ cores. Only the differences.
 * Cortex-M0+ 코어를 쓰는 emu_m0이다. 차이만 적었다. */
#ifndef KW_SOC_EMU_M0P_H
#define KW_SOC_EMU_M0P_H

#include <emu_m0/kw_soc.h>

#define KW_SOC_HAS_MPU 1                /* scripts/kwemu with mpu=True: PMSAv6, 8 regions
                                         * scripts/kwemu에서 mpu=True이면 PMSAv6 영역 8개를 쓴다. */

#endif /* KW_SOC_EMU_M0P_H / KW_SOC_EMU_M0P_H 헤더 가드 */
