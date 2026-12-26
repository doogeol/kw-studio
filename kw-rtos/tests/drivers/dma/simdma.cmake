# The common suite on the synthetic controller: it tests the class core, and the suite itself.
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
set(simdma ${dma_suite} bench_simdma.c test_simdma.c ${dma_models}/simdma_model.c ${dma_args}
    ${CMAKE_CURRENT_LIST_DIR}/simdma.overlay.dts)
kw_add_host_test(dma_class ${simdma} CONFIG KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_class_min ${simdma} CONFIG KW_CFG_DMA_CHANNELS=7)
kw_add_host_test(dma_class_l32 ${simdma} CONFIG KW_CFG_DMA_CACHE_LINE=32 KW_CFG_DMA_CHANNELS=32)

# A driver in a module.
kw_add_host_test(dma_class_mod VARIANTS c01 SOURCES test_dma_module.c simdma.c ${KW_TEST_STUB_KERNEL} ${dma_models}/simdma_model.c
                 COMPONENTS arch soc DTS full DT_OVERLAYS ${CMAKE_CURRENT_LIST_DIR}/module.overlay.dts DT_MODULES simdma nodata
                 CONFIG KW_CFG_DRIVER_MODULES=1 DEFINES SIMDMA_ANY_CLOSED=0)      # KW_MODULE_BUILD says so in a real module

# Negative controls, each with one defect. The burst of a peripheral is not compared with those of the controller; the lock
# is released while the driver starts the hardware, so that the handler can come before the slot is busy; a driver starts a
# transfer that no request paces; a channel that was released without a confirmed stop goes on calling its old owner.
set(core ${KW_ROOT}/drivers/dma/dma_core.c)
kw_dma_control(dma_class_burst_control ${core} "(x->burst != 0u ? x->burst : 1u))" "0u && 0)" ${simdma})
kw_dma_control(dma_class_lock_control ${core} "r = DMA_OP(dev, start)(dev, chan, x, wl);"
               "kw_drv_spin_unlock(&c->lock, key); r = DMA_OP(dev, start)(dev, chan, x, wl); key = kw_drv_spin_lock(&c->lock);"
               ${simdma})
kw_dma_control(dma_class_lost_control ${core} "ch->state = KW_DMA_CH_LOST;" "ch->state = KW_DMA_CH_BUSY;" ${simdma})
kw_dma_control(dma_class_unpaced_control ${CMAKE_CURRENT_LIST_DIR}/simdma.c "ctrl = x->dir | wl << 2" "ctrl = wl << 2" ${simdma})
