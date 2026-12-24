# Class spi: the class core and the model controller xspi. spi_kinds.c: two controllers that lack one of the operations.
set(models ${KW_ROOT}/tests/models)
set(world spi_world.c ${models}/xspi_model.c ${models}/kw_regfile.c)
set(tree DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts)

# Deterministic, on the kernel stand-in.
set(all VARIANTS c01 SOURCES test_spi.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})
kw_add_host_test(drivers_spi ${all})
# The same with one of the controller drivers in a "module".
kw_add_host_test(drivers_spi_module ${all} DT_MODULES spiplain CONFIG KW_CFG_DRIVER_MODULES=1)

# Negative control: a controller driver that keeps the chip selected after an error.
set(driver ${KW_ROOT}/drivers/spi/xspi.c)
set(good "        r = xspi_bytes(dev, bufs[i].tx, bufs[i].rx, bufs[i].len);\n")
file(READ ${driver} text)
string(REPLACE "${good}" "${good}    if (r != KW_OK)\n        return r;\n" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT xspi_defect.c CONTENT "${defect}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
kw_add_host_test(drivers_spi_control VARIANTS c01 EXPECT FAIL SOURCES test_spi.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})
get_target_property(files host_drivers_spi_control_c01.normal SOURCES)
list(FILTER files EXCLUDE REGEX "/spi/xspi[.]c$")
set_property(TARGET host_drivers_spi_control_c01.normal PROPERTY SOURCES ${files} ${CMAKE_CURRENT_BINARY_DIR}/xspi_defect.c)
