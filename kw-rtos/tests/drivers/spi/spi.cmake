# Class spi: the class core and the model controllers xspi and xqspi. spi_kinds.c: two controllers that lack one of the
# operations.
# spi 클래스 코어와 모델 컨트롤러 xspi, xqspi를 검사한다. spi_kinds.c에는 각각 연산 하나가 빠진 컨트롤러 두 개가 있다.
set(models ${KW_ROOT}/tests/models)
set(world spi_world.c ${models}/xspi_model.c ${models}/xqspi_model.c ${models}/kw_regfile.c)
set(tree DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts)

# Deterministic, on the kernel stand-in.
# 커널 대역에서 항상 같은 결과를 낸다.
set(all VARIANTS c01 SOURCES test_spi.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})
kw_add_host_test(drivers_spi ${all})
# The same with one of the controller drivers in a "module".
# 컨트롤러 드라이버 하나를 모듈에 넣고 같은 테스트를 한다.
kw_add_host_test(drivers_spi_module ${all} DT_MODULES spiplain CONFIG KW_CFG_DRIVER_MODULES=1)

# One test source for both controllers with each DMA controller and without one, each also as a chip revision ("small") whose
# controller has one data line, 4 bytes in each FIFO and no CTRL.RXDIS. A DMA-250 moves one unit for each request, with the small
# revision blocks of two.
# 두 컨트롤러에 각 DMA 컨트롤러를 연결하거나 DMA 없이 같은 테스트 소스를 쓴다. 데이터 라인이 하나이고 각 FIFO가 4바이트이며
# CTRL.RXDIS가 없는 칩 리비전("small")에서도 각각 실행한다. DMA-250은 요청마다 한 단위씩, small 리비전에서는 두 단위씩 블록으로
# 옮긴다.
include(${CMAKE_CURRENT_LIST_DIR}/spi_matrix.inc)
set(small SPI_WORLD_LINES=1u SPI_WORLD_DEPTH=4u)
foreach(row "spi_loop NONE" "spi_dma 80" "spi_dma250 250" "spi_dma330 330"
            "qspi_loop NONE 0" "qspi_dma 80 0" "qspi_dma250 250 0" "qspi_dma330 330 0")
  separate_arguments(row)
  list(POP_FRONT row area)
  kw_spi_world(w ${row})
  set(common VARIANTS c01 SOURCES test_spi_dma.c ${w_src} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS full DT_OVERLAYS ${w_dts})
  set(${area} ${common} DEFINES ${w_def})
  kw_add_host_test(drivers_${area} ${${area}})
  if(area MATCHES "dma250")
    list(APPEND common ${CMAKE_CURRENT_LIST_DIR}/spi_dma250_blocks.overlay.dts)
  endif()
  kw_add_host_test(drivers_${area}_small ${common} DEFINES ${w_def} ${small})
endforeach()

# kw_spi_replace(<area> <file> <by>): the area runs with <by> in the place of drivers/spi/<file>.
# kw_spi_replace(<area> <file> <by>)는 이 영역에서 drivers/spi/<file> 대신 <by>를 사용한다.
function(kw_spi_replace area file by)
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/spi/${file}[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files} ${by})
endfunction()
# The helper of the drivers against a scripted class dma: the test compiles it itself. Without and with a data cache.
# 테스트에서 드라이버의 도우미를 직접 컴파일해 정해진 순서로 응답하는 dma 클래스와 함께 검사한다. 데이터 캐시가 없을 때와 있을 때
# 모두 실행한다.
foreach(row "drivers_spi_dma_helper 4" "drivers_spi_dma_helper_line 32")
  separate_arguments(row)
  list(POP_FRONT row area line)
  kw_add_host_test(${area} VARIANTS c01 SOURCES test_spi_dma_helper.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
                   DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/spi_dma.overlay.dts
                   CONFIG KW_CFG_DMA_CACHE_LINE=${line})
  kw_spi_replace(${area} spi_dma "")
endforeach()
include(${KW_ROOT}/tests/harness/guard_controls.inc)
kw_guard_controls(drivers_spi_dma_helper LAYERS SPI_DMA_M3 TEST
                  VARIANTS c01 SOURCES test_spi_dma_helper.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
                  DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/spi.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/spi_dma.overlay.dts)
kw_spi_replace(drivers_spi_dma_helper_no_spi_dma_m3_control spi_dma "")

# Clocks: every one is switched off as often as on, and no controller is touched without its own and that of its DMA controller.
# One controller of each kind, with each DMA controller.
# 클록을 켠 횟수만큼 각각 끄는지, 컨트롤러 자체 클록과 DMA 컨트롤러 클록을 모두 켰을 때만 접근하는지 검사한다. 종류별로 컨트롤러
# 하나씩을 각 DMA 컨트롤러와 조합한다.
foreach(dma 80 250 330)
  kw_spi_world(w ${dma} 3)
  kw_add_host_test(drivers_spi_clocks_${dma} VARIANTS c01 SOURCES test_spi_clocks.c ${w_src} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
                   DTS full DT_OVERLAYS ${w_dts} ${CMAKE_CURRENT_SOURCE_DIR}/spi_clocks.overlay.dts DEFINES ${w_def})
  target_include_directories(t_drivers_spi_clocks_${dma}_c01 PRIVATE ${KW_ROOT}/tests/drivers/i2c)     # simclk.h
      # simclk.h 헤더
endforeach()

# Negative controls of DMA, each with one defect: the transfer is taken for complete when the first of the two channels is; the
# result is that of the wait and not what the channels say; the loop gives as many bytes as the transmit FIFO takes.
# 결함을 하나씩 넣은 DMA 음성 대조군이다. 두 채널 중 하나만 끝나도 전송 완료로 보거나, 채널이 알려 준 결과 대신 대기 결과를
# 쓰거나, 루프에서 송신 FIFO가 받는 만큼 바이트를 보낸다.
function(kw_spi_dma_control area file good bad)
  file(READ ${KW_ROOT}/drivers/spi/${file}.c text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in drivers/spi/${file}.c: adapt the planted defect of ${area}")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_ROOT}/drivers/spi/${file}.c)
  file(CONFIGURE OUTPUT ${area}.c CONTENT "${defect}" @ONLY)
  kw_add_host_test(${area} ${ARGN} EXPECT FAIL)
  kw_spi_replace(${area} ${file} ${CMAKE_CURRENT_BINARY_DIR}/${area}.c)
endfunction()
kw_spi_dma_control(drivers_spi_dma_first_control spi_dma "--s->pending == 0u" "--s->pending != 9u" ${spi_dma})
kw_spi_dma_control(drivers_spi_dma_left_control spi_dma "left != 0u ? r : KW_OK" "left != 0u ? 0 * r : KW_OK" ${spi_dma})
kw_spi_dma_control(drivers_spi_dma_room_control xspi "(rxon != 0u ? sent - got : KW_FIELD_GET(XSPI_STATUS_TXLVL, st))"
                   "KW_FIELD_GET(XSPI_STATUS_TXLVL, st)" ${spi_dma})
# The same for xqspi: a FIFO error does not wake the thread; its interrupt stays off behind the first one; the threshold is not the
# burst.
# xqspi에서도 같은 방식으로 검사한다. FIFO 오류가 스레드를 깨우지 않거나, 첫 인터럽트 뒤에 계속 꺼져 있거나, 임계값이 버스트
# 크기와 다르다.
kw_spi_dma_control(drivers_qspi_wake_control xqspi "kw_drv_wake(&d->dma.wait);" "" ${qspi_dma})
kw_spi_dma_control(drivers_qspi_rearm_control xqspi "kw_reg_write32(base + XQSPI_CTRL, d->ctrl);  " "(void)0;" ${qspi_dma})
kw_spi_dma_control(drivers_qspi_threshold_control xqspi "XQSPI_FIFOCFG_THR, d->dma.burst)" "XQSPI_FIFOCFG_THR, d->dma.burst / 2u)" ${qspi_dma})

# Negative control: a controller driver that keeps the chip selected after an error.
# 오류가 발생한 뒤에도 칩 선택을 유지하는 컨트롤러 드라이버로 음성 대조 테스트를 한다.
set(driver ${KW_ROOT}/drivers/spi/xspi.c)
set(good "        r = xspi_move(dev, bufs[i].rx == NULL ? ctrl | XSPI_CTRL_RXDIS : ctrl, bufs[i].tx, bufs[i].rx, bufs[i].len);\n")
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
