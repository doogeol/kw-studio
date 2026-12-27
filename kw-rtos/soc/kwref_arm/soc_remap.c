/* TEMPORARY placeholder, STUB: how this chip shows a vector table in RAM at address 0 is unknown.
 * 임시 스텁이다. 이 칩이 RAM의 벡터 테이블을 주소 0에 표시하는 방법은 아직 모른다. */
#include <kw/kw_arch.h>

#if KW_CFG_VECTOR_MODE == KW_VECTOR_REMAP
void kw_soc_vector_remap(const void *table)
{
    KWREF_ARM_REG(KW_SOC_REMAP_ADDR) = (uint32_t)(uintptr_t)table;
    __asm volatile("dsb sy\n isb" : : : "memory");
}
#endif
