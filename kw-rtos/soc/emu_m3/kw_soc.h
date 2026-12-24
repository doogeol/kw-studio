/* emu_m0 with Cortex-M3 cores. Only the differences. */
#ifndef KW_SOC_EMU_M3_H
#define KW_SOC_EMU_M3_H

#include <emu_m0/kw_soc.h>

#define KW_SOC_HAS_MPU 1                /* scripts/kwemu with mpu=True: PMSAv7, 8 regions */
#define KW_SOC_HAS_GLOBAL_MONITOR 1     /* with global_monitor=True. The runners of tests/emu/kernel switch it on for an image
                                         * with KW_ATOMIC_NATIVE only: no other image may depend on it */

#endif /* KW_SOC_EMU_M3_H */
