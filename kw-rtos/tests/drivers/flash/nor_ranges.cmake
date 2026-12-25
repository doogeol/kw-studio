# Requests that leave the chip, for the driver of the devicetree. The tests compile the driver itself, so its object leaves the
# set. drivers_nor_sweep: whatever is asked for, on chips of all sizes; once more without the entry check and the last one: the
# judges have to see it. drivers_nor_guard: every layer alone, the capacity from two sources, the security registers.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
set(rest nor_world.c ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c
    ${KW_ROOT}/tests/harness/spi_mem_tap.c ${KW_TEST_STUB_KERNEL}
    COMPONENTS arch soc DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts)
kw_add_host_test(drivers_nor_sweep VARIANTS c01 SOURCES test_nor_ranges_sweep.c ${rest})
kw_guard_controls(drivers_nor_sweep PATH NOR_L2 NOR_L4 TEST VARIANTS c01 SOURCES test_nor_ranges_sweep.c ${rest})
set(test VARIANTS c01 SOURCES test_flash_guard.c ${rest})
kw_add_host_test(drivers_nor_guard ${test})
kw_add_host_test(drivers_nor_guard_small ${test} CONFIG KW_CFG_STORAGE_GUARD=1)
kw_add_host_test(drivers_nor_guard_no_sfdp ${test} CONFIG KW_CFG_SPI_NOR_SFDP=0)
kw_guard_controls(drivers_nor_guard LAYERS NOR_L1 NOR_L2 NOR_L4 NOR_SEC SEAL LATCH PATH NOR_L2 NOR_L4 TEST ${test})
set(areas drivers_nor_sweep drivers_nor_sweep_blind_control drivers_nor_guard drivers_nor_guard_small drivers_nor_guard_no_sfdp
    drivers_nor_guard_blind_control)
foreach(layer nor_l1 nor_l2 nor_l4 nor_sec seal latch)
  list(APPEND areas drivers_nor_guard_no_${layer}_control)
endforeach()
foreach(area ${areas})
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/flash/spi_nor[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers/flash)
endforeach()
