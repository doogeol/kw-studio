# Two ways to a flash that only its driver may go: a DMA channel, and the life cycle of its driver. With each DMA controller and without,
# with an xspi on all buses and with an xqspi on spi0 and spi3.
# 플래시 드라이버만 사용할 수 있는 두 경로인 DMA 채널과 드라이버 수명 주기 연산을 검사한다. 각 DMA 컨트롤러를 쓸 때와 DMA가 없을
# 때, 모든 버스에 xspi를 쓸 때와 spi0 및 spi3에 xqspi를 쓸 때 각각 검사한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
include(${KW_ROOT}/tests/drivers/planted.inc)
set(spi ${KW_ROOT}/tests/drivers/spi)
include(${spi}/spi_matrix.inc)
set(rest test_flash_doors.c ${KW_ROOT}/tests/models/nor_chip_model.c ${KW_ROOT}/tests/models/spi_plain_model.c ${KW_TEST_STUB_KERNEL})
foreach(row "doors NONE" "doors_dma 80" "doors_dma250 250" "doors_dma330 330" "doors_q_dma 80 0 3" "doors_q_dma330 330 0 3")
  separate_arguments(row)
  list(POP_FRONT row area)
  kw_spi_world(w ${row})
  set(drivers_flash_${area} VARIANTS c01 SOURCES ${rest} ${w_src} COMPONENTS arch soc DTS full DT_OVERLAYS ${w_dts} ${spi}/spi_guard.overlay.dts)
  set(drivers_flash_${area}_def ${w_def})
endforeach()

# Behind kw_add_host_test(): the controllers of the area `like`, for the sources of the test alone.
# kw_add_host_test() 뒤에서 like 영역의 컨트롤러를 테스트 소스에만 지정한다.
function(kw_flash_doors_area area like)
  target_include_directories(t_${area}_c01 PRIVATE ${spi})
  target_compile_definitions(t_${area}_c01 PRIVATE ${${like}_def})
endfunction()
foreach(area doors doors_dma doors_dma250 doors_dma330 doors_q_dma doors_q_dma330)
  kw_add_host_test(drivers_flash_${area} ${drivers_flash_${area}})
  kw_flash_doors_area(drivers_flash_${area} drivers_flash_${area})
endforeach()

# Without the question of the door the driver of the DMA controller still stops everything; without both, a register is written.
# 진입 허가를 확인하지 않아도 DMA 컨트롤러 드라이버가 모두 막는다. 두 검사를 모두 빼면 레지스터에 쓰기가 발생한다.
kw_guard_controls(drivers_flash_doors_dma LAYERS DMA_OWNER PATH DMA_OWNER DMA_ISSUE TEST ${drivers_flash_doors_dma})
foreach(control no_dma_owner blind)
  kw_flash_doors_area(drivers_flash_doors_dma_${control}_control drivers_flash_doors_dma)
endforeach()
kw_guard_controls(drivers_flash_doors ALONE SPI_LIFE TEST ${drivers_flash_doors})
kw_flash_doors_area(drivers_flash_doors_no_spi_life_control drivers_flash_doors)

# kw_flash_doors_defect(<name> <like> <source> <good> <bad>): the area <like>, with <bad> in the place of <good>.
# kw_flash_doors_defect(<name> <like> <source> <good> <bad>)는 <like> 영역에서 <good> 대신 <bad>를 쓴다.
function(kw_flash_doors_defect name like source good bad)
  set(area drivers_flash_doors_${name}_control)
  kw_add_host_test(${area} ${${like}} EXPECT FAIL)
  kw_flash_doors_area(${area} ${like})
  kw_planted_defect(host_${area}_c01 ${source} "${good}" "${bad}")
  target_include_directories(host_${area}_c01.normal PRIVATE ${KW_ROOT}/drivers/flash)          # spi_nor_cmd.h stands beside the source
      # spi_nor_cmd.h는 소스와 같은 디렉터리에 있다.
endfunction()
set(core drivers/dma/dma_core.c)
set(like drivers_flash_doors_dma)
kw_flash_doors_defect(chan ${like} ${core} "g->chan == chan && " "chan != ~0u && ")
kw_flash_doors_defect(reg ${like} ${core} "g->reg == reg && " "reg != 1u && ")
kw_flash_doors_defect(dir ${like} ${core} " && (g->dirs >> dir & 1u) != 0u" "")
kw_flash_doors_defect(dma ${like} ${core} "g->dma == dev && " "dev != NULL && ")
kw_flash_doors_defect(held ${like} ${core} "g != NULL && !kw_spi_is_mine(g->owner)" "g != NULL && g->owner == NULL")
kw_flash_doors_defect(width ${like} ${core} "x->width <= 4u ? " "x->width != 0u ? ")
kw_flash_doors_defect(owner ${like} ${core} "if (owner != 0u && device)" "if (device)")
kw_flash_doors_defect(bus ${like} ${core} " || kw_spi_is_mine(g->owner));" " || g->owner != NULL);")
kw_flash_doors_defect(cuts ${like} ${core} "if (ch->state != KW_DMA_CH_BUSY || " "if (chan < 32u || ")
kw_flash_doors_defect(cuts_330 drivers_flash_doors_dma330 ${core} "if (ch->state != KW_DMA_CH_BUSY || " "if (chan < 32u || ")
kw_flash_doors_defect(again ${like} ${core} "owner = c->ch[chan].flags & KW_DMA_F_OWNER;" "owner = 1u;")
kw_flash_doors_defect(handler ${like} drivers/spi/spi_core.c "kw_thread_self()) && !kw_is_in_isr(); }" "kw_thread_self()); }")
kw_flash_doors_defect(gives_up ${like} drivers/spi/spi_dma.c "failed = r != KW_EPERM;" "failed = 1;")
kw_flash_doors_defect(twin drivers_flash_doors drivers/spi/spi_core.c "mine |= SPI_ROW(i)->owner == flash;" "mine |= SPI_ROW(i) != NULL;")
kw_flash_doors_defect(starts drivers_flash_doors drivers/flash/spi_nor.c "kw_spi_flash_life(dev, KW_SPI_LIFE_START)" "KW_OK")
kw_flash_doors_defect(stops drivers_flash_doors drivers/flash/spi_nor.c "kw_spi_flash_life(dev, KW_SPI_LIFE_STOP)" "KW_OK")
