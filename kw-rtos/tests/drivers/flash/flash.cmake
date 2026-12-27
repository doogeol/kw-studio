# Class flash and driver spi_nor, on the controllers of tests/drivers/spi.
# tests/drivers/spi의 컨트롤러에서 flash 클래스와 spi_nor 드라이버를 검사한다.
set(models ${KW_ROOT}/tests/models)
set(spi ${KW_ROOT}/tests/drivers/spi)
include(${spi}/spi_matrix.inc)                       # kw_spi_world(): other controllers, with each DMA controller
                                                     # kw_spi_world()에서 다른 컨트롤러를 각 DMA 컨트롤러와 조합한다.
set(world nor_world.c ${models}/nor_chip_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c)
set(tree COMPONENTS arch soc DTS full DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts)

# The arithmetic of protected ranges against the printed tables of the data sheets.
# 보호 범위 계산이 데이터시트에 실린 표와 맞는지 검사한다.
kw_add_host_test(drivers_nor_ranges VARIANTS c01 SOURCES test_nor_ranges.c ${KW_TEST_STUB_KERNEL} ${tree})
# Every chip, on the kernel stand-in: without DMA, and with a PL080 behind the controllers.
# 커널 대역에서 모든 칩을 DMA 없이 한 번, 컨트롤러 뒤에 PL080을 연결해 한 번 검사한다.
kw_add_host_test(drivers_nor_chips VARIANTS c01 SOURCES test_flash_chips.c ${world} ${KW_TEST_STUB_KERNEL} ${tree})
set(dma_model ${models}/pl080_model.c)
kw_add_host_test(drivers_nor_chips_dma VARIANTS c01 SOURCES test_flash_chips.c ${world} ${dma_model} ${KW_TEST_STUB_KERNEL}
                 ${tree} ${spi}/spi_dma.overlay.dts)
# The rest of the matrix: the chips on spi0 and spi3, which are an xqspi in the rows with 0 3.
# 나머지 조합은 spi0과 spi3에 칩을 연결한다. 0 3이 있는 행에서 두 컨트롤러는 xqspi다.
foreach(row "chips_dma250 250" "chips_dma330 330" "chips_q NONE 0 3" "chips_q_dma 80 0 3" "chips_q_dma250 250 0 3" "chips_q_dma330 330 0 3")
  separate_arguments(row)
  list(POP_FRONT row area)
  kw_spi_world(w ${row})
  kw_add_host_test(drivers_nor_${area} VARIANTS c01 SOURCES test_flash_chips.c nor_world.c ${models}/nor_chip_model.c ${w_src}
                   ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS full DT_OVERLAYS ${w_dts} ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts
                   DEFINES ${w_def})
  list(APPEND chips drivers_nor_${area})
endforeach()
foreach(area drivers_nor_ranges drivers_nor_chips drivers_nor_chips_dma ${chips})
  target_include_directories(t_${area}_c01 PRIVATE ${spi})
endforeach()

# The devices of the devicetree. The test compiles the driver itself, so its object leaves the set.
# devicetree의 장치들이다. 테스트가 드라이버를 직접 컴파일하므로 기존 드라이버 객체는 목록에서 뺀다.
function(kw_add_flash_dev_test area)
  cmake_parse_arguments(A "" "EXPECT" "OVERLAY;CONFIG;DEFINES;SOURCES" ${ARGN})
  set(more)
  foreach(file ${A_OVERLAY})
    get_filename_component(file ${file} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
    list(APPEND more ${file})
  endforeach()
  set(sources ${world} ${dma_model})
  if(A_SOURCES)
    set(sources nor_world.c ${models}/nor_chip_model.c ${A_SOURCES})
  endif()
  set(rest CONFIG ${A_CONFIG})
  if(A_DEFINES)
    list(APPEND rest DEFINES ${A_DEFINES})
  endif()
  if(A_EXPECT)
    list(APPEND rest EXPECT ${A_EXPECT})
  endif()
  kw_add_host_test(${area} VARIANTS c01 SOURCES test_flash_dev.c ${sources} ${KW_TEST_STUB_KERNEL} ${tree} ${more} ${rest})
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/flash/spi_nor[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers/flash)
endfunction()
kw_add_flash_dev_test(drivers_flash)
kw_add_flash_dev_test(drivers_flash_no_mem_m1_control DEFINES "KW_GUARD_MUT=KW_GUARD_BIT(MEM_M1)" EXPECT FAIL)
kw_add_flash_dev_test(drivers_flash_part OVERLAY flash_py.overlay.dts)          # derived descriptions, one source
    # 여러 파생 구성을 소스 하나로 검사한다.
# A chip revision whose controller has one data line, 4 bytes in each FIFO and no CTRL.RXDIS: no line of the devicetree differs,
# the node of the flash still says four, and the driver finds out what is there.
# 컨트롤러에 데이터 라인이 하나이고 각 FIFO가 4바이트이며 CTRL.RXDIS가 없는 칩 리비전이다. devicetree는 한 줄도 바뀌지 않아 플래시
# 노드에는 여전히 네 라인이 지정돼 있다. 드라이버가 실제 구성을 알아낸다.
kw_add_flash_dev_test(drivers_flash_line1 OVERLAY flash_line1.overlay.dts DEFINES SPI_WORLD_LINES=1 SPI_WORLD_DEPTH=4u)
kw_add_flash_dev_test(drivers_flash_dma OVERLAY ${spi}/spi_dma.overlay.dts)
# The controller for memory commands: with the DMA-330, and a revision of it with one line, short FIFO and a DMA-250.
# 메모리 명령용 컨트롤러를 DMA-330과 조합한다. 라인이 하나이고 FIFO가 짧은 리비전은 DMA-250과 조합한다.
foreach(row "drivers_flash_q_dma330 330 0 3" "drivers_flash_q_line1 250 0 3")
  separate_arguments(row)
  list(POP_FRONT row area)
  kw_spi_world(w ${row})
  list(REMOVE_AT w_dts 0)                            # ${tree} has it
                                                     # ${tree}에 포함돼 있다.
  set(def ${w_def})
  if(area MATCHES line1)
    list(APPEND def SPI_WORLD_LINES=1 SPI_WORLD_DEPTH=4u)
  endif()
  kw_add_flash_dev_test(${area} OVERLAY ${w_dts} SOURCES ${w_src} DEFINES ${def})
endforeach()
kw_add_flash_dev_test(drivers_flash_read_only CONFIG KW_CFG_SPI_NOR_READ_ONLY=1)
kw_add_flash_dev_test(drivers_flash_soft_reset CONFIG KW_CFG_SPI_NOR_SOFT_RESET=1 KW_CFG_SPI_NOR_SFDP=0)

# The interface with callbacks, kw/spinor.h: no device at all. The test includes the source.
# 콜백 인터페이스 kw/spinor.h는 장치를 전혀 사용하지 않는다. 테스트가 소스를 포함한다.
set(callbacks VARIANTS c01 COMPONENTS arch soc guard DTS none SOURCES test_spinor_cb.c ${models}/nor_chip_model.c ${KW_TEST_STUB_KERNEL})
kw_add_host_test(drivers_spinor_cb       ${callbacks})
kw_add_host_test(drivers_spinor_cb_reset ${callbacks} CONFIG KW_CFG_SPI_NOR_SOFT_RESET=1)
foreach(area drivers_spinor_cb drivers_spinor_cb_reset)
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/drivers/flash)
endforeach()

# Threads: the real kernel.
# 스레드 테스트는 실제 커널을 쓴다.
kw_add_host_test(drivers_flash_kernel VARIANTS c01 c04 c04-swlock
  SOURCES test_flash_kernel.c ${models}/nor_chip_model.c ${models}/spi_plain_model.c ${spi}/spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc DTS full
  DT_OVERLAYS ${spi}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash_two.overlay.dts)
foreach(variant c01 c04 c04_swlock)
  target_include_directories(t_drivers_flash_kernel_${variant} PRIVATE ${spi})
endforeach()

# Two chips on one bus, two on others: threads, and a thread that is the hardware. Without DMA and with each controller; all
# buses with an xspi, then spi3 (_q) or spi1 and spi3 (_qq) with an xqspi. The full pair of variants for the first two only.
# 한 버스에 칩 두 개를 연결하고 다른 버스들에 두 개를 더 연결한다. 여러 스레드와 하드웨어 역할을 하는 스레드를 쓴다. DMA가 없을
# 때와 각 DMA 컨트롤러를 쓸 때 모두 검사한다. 먼저 모든 버스에 xspi를 쓰고 이어서 spi3(_q) 또는 spi1과 spi3(_qq)에 xqspi를 쓴다.
# 처음 두 경우에만 두 변형을 모두 실행한다.
foreach(row "two NONE" "two_dma 80" "two_dma250 250" "two_dma330 330" "two_q NONE 3" "two_q_dma 80 3" "two_q_dma250 250 3" "two_q_dma330 330 3"
            "two_qq NONE 1 3" "two_qq_dma 80 1 3" "two_qq_dma250 250 1 3" "two_qq_dma330 330 1 3")
  separate_arguments(row)
  list(POP_FRONT row area)
  kw_spi_world(w ${row})
  set(variants c02)
  if(area MATCHES "^two(_dma)?$" OR area STREQUAL "two_qq_dma330")
    set(variants c02 c04)
  endif()
  kw_add_host_test(drivers_flash_${area} VARIANTS ${variants} SOURCES test_flash_two.c ${models}/nor_chip_model.c ${w_src} ${KW_TEST_POOL}
                   COMPONENTS kernel work arch arch_kernel arch_common soc DTS full
                   DT_OVERLAYS ${w_dts} ${CMAKE_CURRENT_SOURCE_DIR}/flash.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/flash_two.overlay.dts
                   DEFINES ${w_def})
  foreach(variant ${variants})
    target_include_directories(t_drivers_flash_${area}_${variant} PRIVATE ${spi})
  endforeach()
endforeach()

# Negative control: a driver that trusts a chip whose write has not ended. drivers_flash must find it.
# 음성 대조군이다. 쓰기가 끝나지 않은 칩을 신뢰하는 드라이버를 drivers_flash가 찾아내야 한다.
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
