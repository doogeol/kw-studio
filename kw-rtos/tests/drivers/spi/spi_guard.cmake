# The chip select of a flash is closed for the bus API: with an xspi and the two test kinds, with an xqspi on spi0 and spi3, and with
# DMA. The controls leave out one check each: a layer of kw/guard.h, or a clause that no layer stands for.
# 버스 API에서 플래시의 칩 선택 라인을 쓸 수 없는지 검사한다. xspi와 두 테스트용 컨트롤러, spi0과 spi3에 연결한 xqspi, DMA를
# 사용한다. 대조군에서는 kw/guard.h의 한 계층이나 어느 계층에도 속하지 않는 조건을 하나씩 생략한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
include(${KW_ROOT}/tests/drivers/planted.inc)
include(${CMAKE_CURRENT_LIST_DIR}/spi_matrix.inc)
set(rest test_spi_guard.c ${KW_ROOT}/tests/models/nor_chip_model.c ${KW_ROOT}/tests/models/spi_plain_model.c ${KW_TEST_STUB_KERNEL})
foreach(row "drivers_spi_guard NONE" "drivers_spi_guard_q NONE 0 3" "drivers_spi_guard_dma 80")
  separate_arguments(row)
  list(POP_FRONT row area)
  kw_spi_world(w ${row})
  set(${area} VARIANTS c01 SOURCES ${rest} ${w_src} COMPONENTS arch soc DTS full
              DT_OVERLAYS ${w_dts} ${CMAKE_CURRENT_SOURCE_DIR}/spi_guard.overlay.dts)
  set(${area}_def ${w_def})
endforeach()


# Behind kw_add_host_test(): which controllers are an xqspi, for the sources of the test alone.
# kw_add_host_test() 뒤에서 어떤 컨트롤러가 xqspi인지 테스트 소스에만 지정한다.
function(kw_spi_guard_area area like)
  target_include_directories(t_${area}_c01 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(t_${area}_c01 PRIVATE ${${like}_def})
endfunction()
foreach(area drivers_spi_guard drivers_spi_guard_q drivers_spi_guard_dma)
  kw_add_host_test(${area} ${${area}})
  kw_spi_guard_area(${area} ${area})
endforeach()

# Without the entry check the controller still stops everything; without the check of the controller, or that of the line for which
# the driver of a flash asks, something has to get through; without both ways to the controller, and without the lock at the
# controller, too.
# 진입 검사가 없어도 컨트롤러가 모두 차단한다. 컨트롤러 검사를 빼거나 플래시 드라이버가 요청하는 라인 검사를 빼면 일부가 통과해야
# 한다. 컨트롤러로 가는 두 경로를 모두 뺀 경우와 컨트롤러의 잠금을 뺀 경우도 검사한다.
foreach(area drivers_spi_guard drivers_spi_guard_q)
  kw_guard_controls(${area} LAYERS SPI_ENTRY ALONE SPI_HELD SPI_LIFE SPI_ISSUE SPI_OWNER PATH SPI_ENTRY SPI_ISSUE TEST ${${area}})
  foreach(control no_spi_entry no_spi_held no_spi_life no_spi_issue no_spi_owner blind)
    kw_spi_guard_area(${area}_${control}_control ${area})
  endforeach()
endforeach()

# kw_spi_guard_defect(<name> <like> <source> <good> <bad>): the area <like>, with <bad> in the place of <good>.
# kw_spi_guard_defect(<name> <like> <source> <good> <bad>)는 <like> 영역에서 <good> 대신 <bad>를 쓴다.
function(kw_spi_guard_defect name like source good bad)
  set(area drivers_spi_guard_${name}_control)
  kw_add_host_test(${area} ${${like}} EXPECT FAIL)
  kw_spi_guard_area(${area} ${like})
  kw_planted_defect(host_${area}_c01 ${source} "${good}" "${bad}")
endfunction()
set(core drivers/spi/spi_core.c)
kw_spi_guard_defect(row drivers_spi_guard ${core} "    if (row == NULL)\n        return KW_EPERM;" "    if (row == NULL)\n        row = kw_spi_flash_cs;")
kw_spi_guard_defect(nobody drivers_spi_guard ${core} "if (owner != NULL && " "if (")
kw_spi_guard_defect(held drivers_spi_guard ${core} "    if (!spi_is_mine(row->bus, me))\n" "    if (!spi_is_mine(row->bus, me) && cfg->hz == 0u)\n")
kw_spi_guard_defect(open drivers_spi_guard ${core} "    spi_pass[at] = 0u;\n" "")
kw_spi_guard_defect(thread drivers_spi_guard ${core} "(uint32_t)(uintptr_t)me ^ " "(me == (const kw_thread_t *)1) ^ ")
kw_spi_guard_defect(handler drivers_spi_guard ${core} " && !kw_is_in_isr()" "")
kw_spi_guard_defect(twin drivers_spi_guard ${core} "SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u && " "SPI_LIFE, ")
kw_spi_guard_defect(init drivers_spi_guard ${core} " && kw_spi_life(dev, KW_SPI_LIFE_START) != KW_OK)" " && dev == NULL)")
kw_spi_guard_defect(line drivers_spi_guard ${core} "&& SPI_ROW(i)->cs == cs)" "&& SPI_ROW(i)->cs <= cs)")
kw_spi_guard_defect(high drivers_spi_guard ${core} "(cfg->cs & 7u)" "(cfg->cs & 31u)")
# In each controller driver: the check of the word in force, in both operations, and that in front of the set-up.
# 각 컨트롤러 드라이버에서 두 연산에 현재 적용 중인 워드를 검사하고 설정 직전에도 검사한다.
set(issue "r = KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, ")
set(word "KW_FIELD_GET(XSPI_CTRL_CS, ctrl));")
kw_spi_guard_defect(word_transfer drivers_spi_guard drivers/spi/xspi.c "never again */\n    kw_barrier();\n    ${issue}${word}" "*/\n    ${issue}cfg->cs);")
kw_spi_guard_defect(word_mem drivers_spi_guard drivers/spi/xspi.c "d->ctrl;\n    kw_barrier();\n    ${issue}${word}" "d->ctrl;\n    ${issue}cfg->cs);")
kw_spi_guard_defect(word_again drivers_spi_guard drivers/spi/xspi.c "    kw_reg_write32(base + XSPI_CTRL, ctrl | XSPI_CTRL_CSON);\n"
                    "    kw_reg_write32(base + XSPI_CTRL, (ctrl & ~XSPI_CTRL_CS) | (d->ctrl & XSPI_CTRL_CS) | XSPI_CTRL_CSON);\n")
foreach(kind "" q)
  string(TOUPPER "x${kind}spi" up)
  set(like drivers_spi_guard)
  if(kind)
    set(like drivers_spi_guard_q)
  endif()
  set(held "KW_SPI_HELD(${up}_ANY_FLASH_CS, dev, x->flash_cs, cfg->cs)")
  kw_spi_guard_defect(isr${kind} ${like} drivers/spi/x${kind}spi.c "${held}" "(kw_is_in_isr() ? KW_OK : ${held})")
endforeach()
kw_spi_guard_defect(word_q drivers_spi_guard_q drivers/spi/xqspi.c "KW_FIELD_GET(XQSPI_CTRL_CS, d->ctrl))" "cfg->cs)")
kw_spi_guard_defect(setup drivers_spi_guard drivers/spi/xspi.c "KW_SPI_ISSUE(XSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XSPI_CTRL_CS, ctrl))" "KW_OK")
kw_spi_guard_defect(setup_q drivers_spi_guard_q drivers/spi/xqspi.c "KW_SPI_ISSUE(XQSPI_ANY_FLASH_CS, dev, x->flash_cs, KW_FIELD_GET(XQSPI_CTRL_CS, ctrl))" "KW_OK")
