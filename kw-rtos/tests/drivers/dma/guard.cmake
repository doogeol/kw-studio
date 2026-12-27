# Which memory a bus master reaches: kw_dma_map() and the last check of kw_dma_start().
# 버스 마스터가 접근할 수 있는 메모리를 kw_dma_map()과 kw_dma_start()의 마지막 검사에서 확인한다.
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(test SOURCES test_dma_guard.c ${KW_TEST_STUB_KERNEL} ${dma_bench} bench_simdma.c ${dma_models}/simdma_model.c ${dma_args}
    ${CMAKE_CURRENT_LIST_DIR}/simdma.overlay.dts)
kw_add_host_test(dma_guard ${test})
kw_add_host_test(dma_guard_l32 ${test} CONFIG KW_CFG_DMA_CACHE_LINE=32)
kw_add_host_test(dma_guard_small ${test} CONFIG KW_CFG_STORAGE_GUARD=1 KW_CFG_STORAGE_GUARD_BUF=0)
kw_guard_controls(dma_guard LAYERS DMA_M2 DMA_M3 PATH DMA_M2 DMA_M3 TEST ${test})
