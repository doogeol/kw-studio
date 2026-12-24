# Two drivers of one class: a base board with one port, and a derived board that adds a port with another driver. The test
# and the drivers do not differ.
set(args VARIANTS c01 SOURCES test_drv_derived.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS full)
set(dts ${CMAKE_CURRENT_SOURCE_DIR}/base.overlay.dts)
kw_add_host_test(drivers_derived_base ${args} DT_OVERLAYS ${dts})
kw_add_host_test(drivers_derived ${args} DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/derived.overlay.dts)
# The image of the base board has nothing of the second driver.
get_target_property(files host_drivers_derived_base_c01.normal SOURCES)
if(files MATCHES "ptfar" OR NOT files MATCHES "ptnear")
  message(FATAL_ERROR "drivers_derived_base: its sources are not those of its devicetree: ${files}")
endif()

# One application with the drivers of five classes, on a chip and on what is derived from it.
set(models ${KW_ROOT}/tests/models)
set(chip VARIANTS c01 COMPONENTS kernel work arch arch_kernel arch_common soc DTS full CONFIG KW_CFG_SERIAL_RX_RING=16
    SOURCES test_chip.c ${KW_TEST_POOL} ${models}/clk_reg_model.c ${models}/xuart_model.c ${models}/xi2c_model.c
            ${models}/i2c_regdev_model.c ${models}/xtimer_model.c ${models}/xwdt_model.c ${models}/kw_regfile.c)
set(dts ${CMAKE_CURRENT_SOURCE_DIR})
# drivers_chip<suffix>(<suffix> <chip has the erratum> <clocks> [<overlay>] [EXPECT FAIL])
function(chip_test suffix erratum clocks)
  cmake_parse_arguments(A "CONTROL" "" "" ${ARGN})
  set(overlays ${dts}/chip.overlay.dts)
  foreach(name ${A_UNPARSED_ARGUMENTS})
    list(APPEND overlays ${dts}/${name}.overlay.dts)
  endforeach()
  set(expect)
  if(A_CONTROL)
    set(expect EXPECT FAIL)
  endif()
  kw_add_host_test(drivers_chip${suffix} ${chip} ${expect} DT_OVERLAYS ${overlays}
                   DEFINES CHIP_HAS_ERRATUM=${erratum} CLOCKS=${clocks}u)
endfunction()
chip_test(""       0 7)
chip_test(_moved   0 10 moved)
chip_test(_small   0 4 small)
chip_test(_rev     1 7 rev)
chip_test(_rev_moved 1 10 moved rev)                    # a revision of the derived chip
# Negative controls: the later revision on a board that does not say so, and a table of clocks that is shorter than expected.
chip_test(_rev_control   1 7 CONTROL)
chip_test(_small_control 0 7 small CONTROL)

# With its last watchdog the chip has lost the class.
get_target_property(files host_drivers_chip_small_c01.normal SOURCES)
if(files MATCHES "${KW_ROOT}/drivers/watchdog/")
  message(FATAL_ERROR "drivers_chip_small has no watchdog, but compiles the class: ${files}")
endif()

# The suites of three classes on a chip where their device lies elsewhere (moved_*.overlay.dts) are beside those suites:
# drv_serial_moved_suite, drivers_i2c_moved, drivers_timer_moved.
