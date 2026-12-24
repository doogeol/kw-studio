/* kw-bl1: the command words HC_CMD* of the eMMC host controller of this chip. The build names the host
 * (KW_EMMC_HOST in chip.cmake) and compiles the driver that belongs to it. */
#if defined(KW_EMMC_HOST_DW)
#include "emmc_dw.h"
#elif defined(KW_EMMC_HOST_SDHCI)
#include "emmc_sdhci.h"
#else
#error "the build names the eMMC host: KW_EMMC_HOST_DW or KW_EMMC_HOST_SDHCI"
#endif
