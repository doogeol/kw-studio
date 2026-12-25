# Requests that leave the chip, for the driver of the devicetree. The test compiles the driver itself, so its object leaves the
# set; once more with an entry check that lets everything through: the judges have to see it.
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
set(ranges VARIANTS c01 SOURCES test_nor_ranges_sweep.c nor_world.c ${models}/nor_chip_model.c ${spi}/spi_world.c
    ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c ${KW_ROOT}/tests/harness/spi_mem_tap.c ${KW_TEST_STUB_KERNEL}
    COMPONENTS arch soc DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts)
kw_add_host_test(drivers_nor_sweep ${ranges})

set(driver ${KW_ROOT}/drivers/flash/spi_nor.c)
set(good "b == 0u || a >= d->size || b > d->size - a || ")
file(READ ${driver} text)
string(REPLACE "${good}" "" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT ranges_defect/spi_nor.c CONTENT "${defect}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
kw_add_host_test(drivers_nor_sweep_control ${ranges} EXPECT FAIL
                 DEFINES KW_SWEEP_MUTANT=2 "NOR_SOURCE=\"${CMAKE_CURRENT_BINARY_DIR}/ranges_defect/spi_nor.c\"")
foreach(area drivers_nor_sweep drivers_nor_sweep_control)
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/flash/spi_nor[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers/flash)
endforeach()
