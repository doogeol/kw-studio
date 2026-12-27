/* TEMPORARY placeholder. One hook per file: a derived SoC replaces the file that it has to.
 * 임시 구현이다. 파일마다 훅을 하나씩 두므로 파생 SoC는 필요한 파일만 교체한다. */
#include <kw/kw_arch.h>

#if KW_CFG_NUM_CORES > 1
void kw_soc_core_release(uint32_t core) { KWREF_ARM_REG(KW_SOC_CORE_RUN_ADDR) = 1u << core; }
#endif
