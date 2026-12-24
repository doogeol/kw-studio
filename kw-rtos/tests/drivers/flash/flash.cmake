# Class flash and driver spi_nor, on the controllers of tests/drivers/spi.
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
set(world nor_world.c ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/kw_regfile.c)
set(tree COMPONENTS arch soc DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts)

# The arithmetic of protected ranges against the printed tables of the data sheets.
kw_add_host_test(drivers_nor_ranges VARIANTS c01 SOURCES test_nor_ranges.c ${KW_TEST_STUB_KERNEL} ${tree})
# Every chip, on the kernel stand-in: without DMA, and with a PL080 behind the controllers.
kw_add_host_test(drivers_nor_chips VARIANTS c01 SOURCES test_flash_chips.c ${world} ${KW_TEST_STUB_KERNEL} ${tree})
set(dma_model ${models}/pl080_model.c)
kw_add_host_test(drivers_nor_chips_dma VARIANTS c01 SOURCES test_flash_chips.c ${world} ${dma_model} ${KW_TEST_STUB_KERNEL}
                 ${tree} ${spi}/spi_dma.overlay.dts)
foreach(area drivers_nor_ranges drivers_nor_chips drivers_nor_chips_dma)
  target_include_directories(t_${area}_c01 PRIVATE ${spi})
endforeach()

# The devices of the devicetree. The test compiles the driver itself, so its object leaves the set.
function(kw_add_flash_dev_test area)
  cmake_parse_arguments(A "" "OVERLAY;EXPECT" "CONFIG;DEFINES" ${ARGN})
  set(more)
  if(A_OVERLAY)
    get_filename_component(more ${A_OVERLAY} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
  endif()
  set(rest CONFIG ${A_CONFIG})
  if(A_DEFINES)
    list(APPEND rest DEFINES ${A_DEFINES})
  endif()
  if(A_EXPECT)
    list(APPEND rest EXPECT ${A_EXPECT})
  endif()
  kw_add_host_test(${area} VARIANTS c01 SOURCES test_flash_dev.c ${world} ${dma_model} ${KW_TEST_STUB_KERNEL} ${tree} ${more} ${rest})
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/flash/spi_nor[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers/flash)
endfunction()
kw_add_flash_dev_test(drivers_flash)
kw_add_flash_dev_test(drivers_flash_part OVERLAY flash_py.overlay.dts)          # derived descriptions, one source
# A chip revision whose controller has one data line, 4 bytes in each FIFO and no CTRL.RXDIS: no line of the devicetree differs,
# the node of the flash still says four, and the driver finds out what is there.
kw_add_flash_dev_test(drivers_flash_line1 OVERLAY flash_line1.overlay.dts DEFINES SPI_WORLD_LINES=1 SPI_WORLD_DEPTH=4u)
kw_add_flash_dev_test(drivers_flash_dma OVERLAY ${spi}/spi_dma.overlay.dts)
kw_add_flash_dev_test(drivers_flash_read_only CONFIG KW_CFG_SPI_NOR_READ_ONLY=1)
kw_add_flash_dev_test(drivers_flash_soft_reset CONFIG KW_CFG_SPI_NOR_SOFT_RESET=1 KW_CFG_SPI_NOR_SFDP=0)

# The interface with callbacks, kw/spinor.h: no device at all.
kw_add_host_test(drivers_spinor_cb VARIANTS c01 COMPONENTS arch soc DTS none
  SOURCES test_spinor_cb.c ${KW_ROOT}/drivers/flash/spinor_cb.c ${models}/nor_chip_model.c ${KW_TEST_STUB_KERNEL})

# Threads: the real kernel.
kw_add_host_test(drivers_flash_kernel VARIANTS c01 c04 c04-swlock
  SOURCES test_flash_kernel.c ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/kw_regfile.c ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc DTS full
  DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts)
foreach(variant c01 c04 c04_swlock)
  target_include_directories(t_drivers_flash_kernel_${variant} PRIVATE ${spi})
endforeach()

# Two chips on one bus, two on others: threads, and a thread that is the hardware. Without and with DMA.
set(two VARIANTS c02 c04 SOURCES test_flash_two.c ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/kw_regfile.c
    ${dma_model} ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc DTS full
    DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash_two.overlay.dts)
kw_add_host_test(drivers_flash_two ${two})
kw_add_host_test(drivers_flash_two_dma ${two} ${spi}/spi_dma.overlay.dts)
foreach(area drivers_flash_two drivers_flash_two_dma)
  foreach(variant c02 c04)
    target_include_directories(t_${area}_${variant} PRIVATE ${spi})
  endforeach()
endforeach()

# Negative control: a driver that trusts a chip whose write has not ended. drivers_flash must find it.
set(driver ${KW_ROOT}/drivers/flash/spi_nor.c)
set(good "        return nor_ready(dev);")
file(READ ${driver} text)
string(REPLACE "${good}" "        return KW_OK;" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT spi_nor_defect.c CONTENT "${defect}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
kw_add_flash_dev_test(drivers_flash_control DEFINES FLASH_DEFECT=1 EXPECT FAIL)
target_include_directories(t_drivers_flash_control_c01 PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
