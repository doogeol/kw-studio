# The registers of an eMMC host are no device side for a channel of this class (kw/drivers/mmc.h).
# eMMC 호스트의 레지스터는 이 클래스의 채널에서 장치 쪽으로 쓸 수 없다(kw/drivers/mmc.h).
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
set(test SOURCES test_dma_mmc.c ${KW_TEST_STUB_KERNEL} ${dma_bench} bench_simdma.c ${dma_models}/simdma_model.c ${dma_args}
    ${CMAKE_CURRENT_LIST_DIR}/simdma.overlay.dts ${CMAKE_CURRENT_LIST_DIR}/mmc.overlay.dts CONFIG KW_CFG_EMMC=1)
kw_add_host_test(dma_mmc ${test})
kw_dma_control(dma_mmc_control ${KW_ROOT}/drivers/dma/dma_core.c "x->dir != KW_DMA_MEM_TO_MEM && kw_dt_dma_closed(reg, reg + x->width - 1u)"
               "x->dir != KW_DMA_MEM_TO_MEM && 0u * reg != 0u" ${test})
kw_dma_control(dma_mmc_side_control ${KW_ROOT}/drivers/dma/dma_core.c "x->dir == KW_DMA_MEM_TO_DEV ? x->dst : x->src;"
               "x->dst;" ${test})
