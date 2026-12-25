# Requests that leave the RAM disk of the devicetree; and the same with an entry check that lets everything through.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)               # kw_dma_control()
set(sweep VARIANTS c01 SOURCES test_ramdev_sweep.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
    DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/ramdev_sweep.overlay.dts CONFIG KW_CFG_RAMDISK_BYTES=8192)
kw_add_host_test(drivers_ramdev_sweep ${sweep})
kw_dma_control(drivers_ramdev_sweep_control ${KW_ROOT}/drivers/block/ramdev.c "block > BLOCKS || count > BLOCKS - block"
               "(block > BLOCKS && count == 0u)"
               ${sweep} DEFINES KW_SWEEP_MUTANT=2)
include(${KW_ROOT}/tests/harness/guard_controls.inc)
kw_guard_controls(drivers_ramdev_sweep LAYERS MEM_M1 TEST ${sweep})
foreach(area drivers_ramdev_sweep drivers_ramdev_sweep_control drivers_ramdev_sweep_no_mem_m1_control)
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/drivers)
endforeach()
