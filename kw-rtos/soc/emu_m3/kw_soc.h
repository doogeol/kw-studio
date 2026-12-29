/* emu_m0 with Cortex-M3 cores. Only the differences.
 * Cortex-M3 코어를 쓰는 emu_m0이다. 차이만 적었다. */
#ifndef KW_SOC_EMU_M3_H
#define KW_SOC_EMU_M3_H

#include <emu_m0/kw_soc.h>

/* The optional CYCCNT keeps running during sleep on this model.
 * 이 모델에서는 사이클 카운터를 갖춘 코어가 절전 중에도 계속 센다. */
#define KW_SOC_CONTINUOUS_CYCCNT 1
#define KW_SOC_HAS_MPU 1                /* scripts/kwemu with mpu=True: PMSAv7, 8 regions
                                         * scripts/kwemu에서 mpu=True이면 PMSAv7 영역 8개를 쓴다. */
#define KW_SOC_HAS_GLOBAL_MONITOR 1     /* with global_monitor=True. The runners of tests/emu/kernel switch it on for an image
                                         * with KW_ATOMIC_NATIVE only: no other image may depend on it
                                         * global_monitor=True일 때 쓴다. tests/emu/kernel 실행기는 KW_ATOMIC_NATIVE를 쓰는
                                         * 이미지에서만 켠다. 다른 이미지는 여기에 의존하면 안 된다. */

#endif /* KW_SOC_EMU_M3_H / KW_SOC_EMU_M3_H 헤더 가드 */
