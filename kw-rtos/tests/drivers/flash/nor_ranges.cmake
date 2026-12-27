# Requests that leave the chip, for the driver of the devicetree. The tests compile the driver itself, so its object leaves the
# set. drivers_nor_sweep: whatever is asked for, on chips of all sizes; once more without the entry check and the last one: the
# judges have to see it. drivers_nor_guard: every layer alone, the capacity from two sources, the security registers.
# devicetree 드라이버에 칩 범위를 벗어나는 요청을 보낸다. 테스트가 드라이버를 직접 컴파일하므로 기존 드라이버 객체는 목록에서
# 뺀다. drivers_nor_sweep은 모든 크기의 칩에 임의의 요청을 보낸다. 진입 검사와 최종 검사를 빼고 다시 실행했을 때 판정 코드가
# 위반을 감지해야 한다. drivers_nor_guard는 각 계층을 따로 검사하고 두 출처에서 얻은 용량과 보안 레지스터를 확인한다.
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

# Clauses that no layer of kw/guard.h stands for: the test, once without each of them. kw_nor_defect(<area> <test> <good> <bad>)
# compiles <test> with a copy of the driver in which <good> has become <bad>.
# kw/guard.h의 어느 계층에도 속하지 않는 조건을 하나씩 빼고 테스트한다. kw_nor_defect(<area> <test> <good> <bad>)는 <good>을
# <bad>로 교체한 드라이버 복사본으로 <test>를 컴파일한다.
function(kw_nor_defect area source good bad)
  file(READ ${KW_ROOT}/drivers/flash/spi_nor.c text)
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in drivers/flash/spi_nor.c: adapt the planted defect of ${area}")
  endif()
  file(CONFIGURE OUTPUT ${area}/spi_nor_defect.c CONTENT "${defect}" @ONLY)
  kw_add_host_test(${area} VARIANTS c01 SOURCES ${source} ${models}/pl080_model.c ${rest} DEFINES FLASH_DEFECT=1 EXPECT FAIL)
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/flash/spi_nor[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
  target_include_directories(t_${area}_c01 PRIVATE ${spi} ${KW_ROOT}/drivers/flash ${CMAKE_CURRENT_BINARY_DIR}/${area})
endfunction()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_ROOT}/drivers/flash/spi_nor.c)
kw_nor_defect(drivers_flash_pieces_control test_flash_dev.c "nor_ask(dev, kind, off, p, len) : r;" "((void)nor_ask(dev, kind, off, p, len), KW_OK) : r;")
kw_nor_defect(drivers_nor_guard_sec_control test_flash_guard.c
              "((off | len) & (size - 1u)) == 0u) && kw_span_ok(off, len, ((f->sec >> 2) & 3u) << lg)," "size != 0u),")
kw_nor_defect(drivers_nor_guard_left_enable_control test_flash_guard.c
              "        if (!KW_GUARD_CHECK(LATCH, !kw_guard_latched()))" "        if (wren != 0u && !KW_GUARD_CHECK(LATCH, !kw_guard_latched()))")
kw_nor_defect(drivers_nor_guard_erase_size_control test_flash_guard.c "row[3] == kind)" "row[3] != 0u)")
kw_nor_defect(drivers_nor_guard_sreg_control test_flash_guard.c "(kind >= OP_PROTECT || sreg != 0u)" "(kind >= OP_PROTECT)")
