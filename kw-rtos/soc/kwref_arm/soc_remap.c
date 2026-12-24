/* TEMPORARY placeholder, STUB: how this chip shows a vector table in RAM at address 0 is unknown. */
#include "kw/kw_arch.h"

#if KW_CFG_VECTOR_MODE == KW_VECTOR_REMAP
void kw_soc_vector_remap(const void *table)
{
    KWREF_ARM_REG(KW_SOC_REMAP_ADDR) = (uint32_t)(uintptr_t)table;
    __asm volatile("dsb sy\n isb" : : : "memory");
}
#endif
