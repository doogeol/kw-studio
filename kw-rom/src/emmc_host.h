/* kw-rom: the command words (HC_CMD*) of the eMMC host that this chip has. KW_EMMC_HOST in chips/<chip>/chip.cmake
 * names the host; the build turns it into one of these macros and compiles the driver of the same name. */
#if defined(KW_EMMC_HOST_DW)
#include "emmc_dw.h"
#elif defined(KW_EMMC_HOST_SDHCI)
#include "emmc_sdhci.h"
#else
#error "the build names no eMMC host: KW_EMMC_HOST in chip.cmake"
#endif
