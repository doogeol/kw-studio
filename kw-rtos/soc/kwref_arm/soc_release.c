/* TEMPORARY placeholder. One hook per file: a derived SoC replaces the file that it has to. */
#include "kw/kw_arch.h"

#if KW_CFG_NUM_CORES > 1
void kw_soc_core_release(uint32_t core) { KWREF_ARM_REG(KW_SOC_CORE_RUN_ADDR) = 1u << core; }
#endif
