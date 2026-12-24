# Class spi: the class core and the model controller xspi. spi_kinds.c: two controllers that lack one of the operations.
set(models ${KW_ROOT}/tests/models)
set(world spi_world.c ${models}/xspi_model.c ${models}/kw_regfile.c)
set(tree DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts)

# Deterministic, on the kernel stand-in.
set(all VARIANTS c01 SOURCES test_spi.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})
kw_add_host_test(drivers_spi ${all})
# The same with one of the controller drivers in a "module".
kw_add_host_test(drivers_spi_module ${all} DT_MODULES spiplain CONFIG KW_CFG_DRIVER_MODULES=1)

# With DMA: a PL080. The same for a chip revision whose controller has one data line, 4 bytes in each FIFO and no CTRL.RXDIS.
set(dma SOURCES test_spi_dma.c ${world} ${models}/pl080_model.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
    DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/spi_dma.overlay.dts)
kw_add_host_test(drivers_spi_dma VARIANTS c01 ${dma})
kw_add_host_test(drivers_spi_dma_small VARIANTS c01 ${dma} DEFINES SPI_WORLD_LINES=1u SPI_WORLD_DEPTH=4u)

# kw_spi_replace(<area> <file> <by>): the area runs with <by> in the place of drivers/spi/<file>.
function(kw_spi_replace area file by)
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/spi/${file}[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files} ${by})
endfunction()
# The helper of the drivers against a scripted class dma: the test compiles it itself.
kw_add_host_test(drivers_spi_dma_helper VARIANTS c01 SOURCES test_spi_dma_helper.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
                 DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/spi_dma.overlay.dts)
kw_spi_replace(drivers_spi_dma_helper spi_dma "")

# Negative controls of DMA, each with one defect: the transfer is taken for complete when the first of the two channels is; the
# result is that of the wait and not what the channels say; the loop gives as many bytes as the transmit FIFO takes.
function(kw_spi_dma_control area file good bad)
  file(READ ${KW_ROOT}/drivers/spi/${file}.c text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in drivers/spi/${file}.c: adapt the planted defect of ${area}")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_ROOT}/drivers/spi/${file}.c)
  file(CONFIGURE OUTPUT ${area}.c CONTENT "${defect}" @ONLY)
  kw_add_host_test(${area} VARIANTS c01 ${dma} EXPECT FAIL)
  kw_spi_replace(${area} ${file} ${CMAKE_CURRENT_BINARY_DIR}/${area}.c)
endfunction()
kw_spi_dma_control(drivers_spi_dma_first_control spi_dma "--s->pending == 0u" "--s->pending != 9u")
kw_spi_dma_control(drivers_spi_dma_left_control spi_dma "left != 0u ? r : KW_OK" "left != 0u ? 0 * r : KW_OK")
kw_spi_dma_control(drivers_spi_dma_room_control xspi "(rxon != 0u ? sent - got : KW_FIELD_GET(XSPI_STATUS_TXLVL, st))"
                   "KW_FIELD_GET(XSPI_STATUS_TXLVL, st)")

# Negative control: a controller driver that keeps the chip selected after an error.
set(driver ${KW_ROOT}/drivers/spi/xspi.c)
set(good "        r = xspi_move(dev, bufs[i].rx == NULL ? XSPI_CTRL_RXDIS : 0u, bufs[i].tx, bufs[i].rx, bufs[i].len);\n")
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
