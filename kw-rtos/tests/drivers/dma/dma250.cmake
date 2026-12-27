# The Arm DMA-250: the common suite and its own cases on two integrations, one with all that the driver can use and one with
# the defaults of every option.
# Arm DMA-250의 두 가지 통합 구성에서 공통 테스트와 전용 테스트를 실행한다. 한쪽은 드라이버가 쓸 수 있는 기능을 모두 넣고 다른
# 쪽은 모든 옵션에 기본값을 쓴다.
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
set(dma250 ${dma_suite} bench_dma250.c test_dma250.c ${dma_models}/dma250_model.c ${dma_models}/clk_reg_model.c ${dma_args}
    ${CMAKE_CURRENT_LIST_DIR}/dma250.overlay.dts)
set(dma250_tied ${dma250} ${CMAKE_CURRENT_LIST_DIR}/dma250_tied.overlay.dts)
kw_add_host_test(dma_dma250 ${dma250} CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DMA_CHANNELS=32 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_dma250_min ${dma250_tied})
kw_add_host_test(dma_dma250_slots ${dma250_tied} CONFIG KW_CFG_DMA_CHANNELS=7)      # the hardware has 8
    # 하드웨어에는 8개가 있다.

# Negative controls, each with one defect: a receive that no request paces; a stop that does not wait for the hardware; a
# handler that does not know the context error.
# 결함을 하나씩 넣은 음성 대조군. 요청에 맞추지 않는 수신, 하드웨어를 기다리지 않는 정지, 문맥 오류를 모르는 핸들러다.
set(driver ${KW_ROOT}/drivers/dma/dma250.c)
kw_dma_control(dma_dma250_unpaced_control ${driver} "ctrl |= DMA250_CTRL_SRCTRIG;" "ctrl |= 0u;" ${dma250_tied})
kw_dma_control(dma_dma250_stop_control ${driver} "r = kw_reg_poll32(ch + DMA250_CH_CMD, DMA250_CMD_ENABLE, 0u, DMA250_POLL_US);"
               "r = KW_OK;" ${dma250_tied})
kw_dma_control(dma_dma250_context_control ${driver} "ctx = kw_reg_read32(base + DMA250_STATUS) & DMA250_STAT_CTXERR;"
               "ctx = 0u;" ${dma250_tied})
