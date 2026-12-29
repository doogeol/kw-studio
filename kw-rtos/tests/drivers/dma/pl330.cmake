# The Arm DMA-330. The areas differ in the build of the hardware, too: bench_pl330.c.
# Arm DMA-330. 테스트 영역마다 하드웨어 구성도 다르다(bench_pl330.c).
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
set(pl330 EXTRA_DEVICE dma ${dma_suite} bench_pl330.c test_pl330.c ${dma_models}/pl330_model.c ${dma_args})
set(lines ${CMAKE_CURRENT_LIST_DIR}/pl330.overlay.dts)
set(combined ${CMAKE_CURRENT_LIST_DIR}/pl330_combined.overlay.dts)
set(small ${CMAKE_CURRENT_LIST_DIR}/pl330_small.overlay.dts)
kw_add_host_test(dma_pl330 ${pl330} ${lines} CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_pl330_min ${pl330} ${combined})
kw_add_host_test(dma_pl330_l32 ${pl330} ${lines} CONFIG KW_CFG_DMA_CACHE_LINE=32)
kw_add_host_test(dma_pl330_small ${pl330} ${combined} ${small} CONFIG KW_CFG_DMA_CHANNELS=4)

# Negative controls. A peripheral that raises other requests than the consumer and the devicetree say; a stop that believes the
# address register before the thread has loaded it; one that takes for written what the write queue still holds; a program without the DMAFLUSHP that drops what the interface remembers;
# a stop that counts as confirmed while the debug interface still holds the DMAGO of the channel.
# 음성 대조군이다. 사용자와 devicetree가 명시한 것과 다른 요청을 올리는 주변 장치, 스레드가 주소를 불러오기 전에 주소 레지스터를
# 믿는 정지 처리, 쓰기 큐에 남은 내용을 기록된 것으로 보는 정지 처리, 인터페이스가 기억하는 요청을 지울 DMAFLUSHP가 빠진 프로그램,
# 디버그 인터페이스에 채널의 DMAGO가 남아 있는데도 정지가 확인됐다고 보는 처리다.
kw_add_host_test(dma_pl330_unpaced_control SOURCES unpaced_pl330.c ${KW_TEST_STUB_KERNEL} ${dma_bench} bench_pl330.c
                 ${dma_models}/pl330_model.c ${dma_args} ${lines} EXPECT FAIL)
set(driver ${KW_ROOT}/drivers/dma/pl330.c)
kw_dma_control(dma_pl330_stale_control ${driver} "} else if (pc < PL330_PROG_BODY) {" "} else if (pc == 1u) {" ${pl330} ${lines})
kw_dma_control(dma_pl330_queue_control ${driver} "if (!waits) {" "if (!waits && n == ~0u) {" ${pl330} ${lines})
kw_dma_control(dma_pl330_late_control ${driver} "if (late != 0u && pl330_debug_idle(base) != KW_OK)" "if (0)" ${pl330} ${lines})
kw_dma_control(dma_pl330_flush_control ${driver} "(cfg->flags & PL330_F_NO_FLUSHP) == 0u" "0" ${pl330} ${lines})
