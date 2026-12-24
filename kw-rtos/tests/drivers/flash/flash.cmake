# Class flash and driver spi_nor, on the controllers of tests/drivers/spi.
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
set(world nor_world.c ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/kw_regfile.c)
set(tree COMPONENTS arch soc DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts)

# The arithmetic of protected ranges against the printed tables of the data sheets.
kw_add_host_test(drivers_nor_ranges VARIANTS c01 SOURCES test_nor_ranges.c ${KW_TEST_STUB_KERNEL} ${tree})
# Every chip, on the kernel stand-in.
kw_add_host_test(drivers_nor_chips VARIANTS c01 SOURCES test_flash_chips.c ${world} ${KW_TEST_STUB_KERNEL} ${tree})
foreach(area drivers_nor_ranges drivers_nor_chips)
  target_include_directories(t_${area}_c01 PRIVATE ${spi})
endforeach()

# The devices of the devicetree. The test compiles the driver itself, so its object leaves the set.
function(kw_add_flash_dev_test area)
  cmake_parse_arguments(A "" "OVERLAY;EXPECT" "CONFIG;DEFINES" ${ARGN})
  set(more)
  if(A_OVERLAY)
    set(more ${CMAKE_CURRENT_SOURCE_DIR}/${A_OVERLAY})
  endif()
  set(rest CONFIG ${A_CONFIG})
  if(A_EXPECT)
    list(APPEND rest DEFINES ${A_DEFINES} EXPECT ${A_EXPECT})
  endif()
  kw_add_host_test(${area} VARIANTS c01 SOURCES test_flash_dev.c ${world} ${KW_TEST_STUB_KERNEL} ${tree} ${more} ${rest})
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/flash/spi_nor[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers/flash)
endfunction()
kw_add_flash_dev_test(drivers_flash)
kw_add_flash_dev_test(drivers_flash_part OVERLAY flash_py.overlay.dts)          # derived descriptions, one source
kw_add_flash_dev_test(drivers_flash_line1 OVERLAY flash_line1.overlay.dts)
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

# Negative control: a driver that trusts a chip whose write has not ended. drivers_flash must find it.
set(driver ${KW_ROOT}/drivers/flash/spi_nor.c)
set(good "r = kw_dev_is_ready(dev) ? nor_ready(dev) : KW_ENODEV;")
file(READ ${driver} text)
string(REPLACE "${good}" "r = kw_dev_is_ready(dev) ? KW_OK : KW_ENODEV;" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT spi_nor_defect.c CONTENT "${defect}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
kw_add_flash_dev_test(drivers_flash_control DEFINES FLASH_DEFECT=1 EXPECT FAIL)
target_include_directories(t_drivers_flash_control_c01 PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
