# Two drivers of one class: a base board with one port, and a derived board that adds a port with another driver. The test
# and the drivers do not differ.
# 한 클래스에 드라이버 두 개가 있다. 기반 보드는 포트 하나가 있고 파생 보드는 다른 드라이버를 쓰는 포트를 추가한다. 테스트와
# 드라이버는 동일하다.
set(args VARIANTS c01 SOURCES test_drv_derived.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS full)
set(dts ${CMAKE_CURRENT_SOURCE_DIR}/base.overlay.dts)
kw_add_host_test(drivers_derived_base ${args} DT_OVERLAYS ${dts})
kw_add_host_test(drivers_derived ${args} DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/derived.overlay.dts)
# The image of the base board has nothing of the second driver.
# 기반 보드의 이미지에는 두 번째 드라이버의 내용이 전혀 없다.
get_target_property(files host_drivers_derived_base_c01.normal SOURCES)
if(files MATCHES "ptfar" OR NOT files MATCHES "ptnear")
  message(FATAL_ERROR "drivers_derived_base: its sources are not those of its devicetree: ${files}")
endif()

# One application with the drivers of five classes, on a chip and on what is derived from it.
# 한 칩과 그 파생 칩에서 다섯 클래스의 드라이버를 쓰는 애플리케이션 하나를 실행한다.
set(models ${KW_ROOT}/tests/models)
set(chip VARIANTS c01 COMPONENTS kernel work arch arch_kernel arch_common soc DTS full CONFIG KW_CFG_SERIAL_RX_RING=16
    SOURCES test_chip.c ${KW_TEST_POOL} ${models}/clk_reg_model.c ${models}/xuart_model.c ${models}/xi2c_model.c
            ${models}/i2c_regdev_model.c ${models}/xtimer_model.c ${models}/xwdt_model.c ${models}/kw_regfile.c)
set(dts ${CMAKE_CURRENT_SOURCE_DIR})
# drivers_chip<suffix>(<suffix> <chip has the erratum> <clocks> [<overlay>] [EXPECT FAIL])
# drivers_chip<suffix>(<suffix> <칩에 정오표 항목이 있는지> <클록> [<오버레이>] [EXPECT FAIL]) 호출 형식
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
                                                        # 파생 칩의 리비전
# Negative controls: the later revision on a board that does not say so, and a table of clocks that is shorter than expected.
# 음성 대조군은 이후 리비전을 쓰면서 명시하지 않은 보드와 예상보다 짧은 클록 표다.
chip_test(_rev_control   1 7 CONTROL)
chip_test(_small_control 0 7 small CONTROL)

# With its last watchdog the chip has lost the class.
# 칩에서 마지막 워치독이 사라지면서 해당 클래스도 사라졌다.
get_target_property(files host_drivers_chip_small_c01.normal SOURCES)
if(files MATCHES "${KW_ROOT}/drivers/watchdog/")
  message(FATAL_ERROR "drivers_chip_small has no watchdog, but compiles the class: ${files}")
endif()

# The suites of three classes on a chip where their device lies elsewhere (moved_*.overlay.dts) are beside those suites:
# drv_serial_moved_suite, drivers_i2c_moved, drivers_timer_moved.
# 장치 위치가 바뀐 칩(moved_*.overlay.dts)에서 세 클래스를 시험하는 모음은 각 원래 모음 옆의 drv_serial_moved_suite,
# drivers_i2c_moved, drivers_timer_moved다.
