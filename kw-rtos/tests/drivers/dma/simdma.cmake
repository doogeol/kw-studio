# The common suite on the synthetic controller: it tests the class core, and the suite itself.
# 가상 컨트롤러에서 돌리는 공통 테스트다. 클래스 코어와 테스트 자체를 함께 검사한다.
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
set(simdma ${dma_suite} bench_simdma.c test_simdma.c ${dma_models}/simdma_model.c ${dma_args}
    ${CMAKE_CURRENT_LIST_DIR}/simdma.overlay.dts)
kw_add_host_test(dma_class ${simdma} CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_class_min ${simdma} CONFIG KW_CFG_DMA_CHANNELS=7)
kw_add_host_test(dma_class_l32 ${simdma} CONFIG KW_CFG_DMA_CACHE_LINE=32 KW_CFG_DMA_CHANNELS=32)

# A driver in a module.
# 모듈 안의 드라이버
kw_add_host_test(dma_class_mod VARIANTS c01 SOURCES test_dma_module.c simdma.c ${KW_TEST_STUB_KERNEL} ${dma_models}/simdma_model.c
                 COMPONENTS arch soc DTS full DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/module.overlay.dts DT_MODULES simdma nodata
                 CONFIG KW_CFG_DRIVER_MODULES=1 DEFINES SIMDMA_ANY_CLOSED=0)      # KW_MODULE_BUILD says so in a real module
                     # 실제 모듈에서는 KW_MODULE_BUILD가 이를 나타낸다.

# Negative controls, each with one defect. The burst of a peripheral is not compared with those of the controller; the lock
# is released while the driver starts the hardware, so that the handler can come before the slot is busy; a driver starts a
# transfer that no request paces; a channel that was released without a confirmed stop goes on calling its old owner.
# 결함을 하나씩 넣은 음성 대조군이다. 주변 장치의 버스트를 컨트롤러가 지원하는 값과 비교하지 않는 경우, 드라이버가 하드웨어를
# 시작하는 동안 락을 놓아 slot이 사용 중이 되기 전에 핸들러가 들어오는 경우, 요청으로 속도를 조절하지 않는 전송을 드라이버가
# 시작하는 경우, 정지 확인 없이 반납한 채널이 이전 소유자에게 계속 콜백을 보내는 경우다.
set(core ${KW_ROOT}/drivers/dma/dma_core.c)
kw_dma_control(dma_class_burst_control ${core} "x->burst != 0u && kw_dma_burst(" "0 && kw_dma_burst(" ${simdma})
kw_dma_control(dma_class_lock_control ${core} "r = DMA_OP(dev, start)(dev, chan, x, wl);"
               "kw_drv_spin_unlock(&c->lock, key); r = DMA_OP(dev, start)(dev, chan, x, wl); key = kw_drv_spin_lock(&c->lock);"
               ${simdma})
kw_dma_control(dma_class_lost_control ${core} "ch->state = KW_DMA_CH_LOST;" "ch->state = KW_DMA_CH_BUSY;" ${simdma})
kw_dma_control(dma_class_unpaced_control ${CMAKE_CURRENT_LIST_DIR}/simdma.c "ctrl = x->dir | wl << 2" "ctrl = wl << 2" ${simdma})
