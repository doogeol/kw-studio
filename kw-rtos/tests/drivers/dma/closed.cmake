# The register blocks that are closed to DMA (kw/drivers/dma.h), on every controller: the class core, the drivers, and a judge at the
# bus of the controller.
# 모든 컨트롤러에서 DMA 접근을 막은 레지스터 블록(kw/drivers/dma.h)을 검사한다. 클래스 코어와 드라이버 외에 컨트롤러 버스에서도
# 판정한다.
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(dir ${CMAKE_CURRENT_LIST_DIR})
set(on_sim   bench_simdma.c ${dma_models}/simdma_model.c)
set(on_pl080 bench_pl080.c ${dma_models}/pl080_model.c ${dma_models}/clk_reg_model.c)
set(on_pl330 bench_pl330.c ${dma_models}/pl330_model.c)
set(on_dma250 bench_dma250.c ${dma_models}/dma250_model.c ${dma_models}/clk_reg_model.c)
set(number_sim 0)
set(number_pl080 80)
set(number_pl330 330)
set(number_dma250 250)
set(overlay_sim simdma)
foreach(ip sim pl080 pl330 dma250)
  if(NOT DEFINED overlay_${ip})
    set(overlay_${ip} ${ip})
  endif()
  set(closed_${ip} EXTRA_DEVICE dma SOURCES test_dma_closed.c ${KW_TEST_STUB_KERNEL} ${dma_bench} ${on_${ip}} ${dma_args}
      ${dir}/${overlay_${ip}}.overlay.dts ${dir}/closed.overlay.dts CONFIG KW_CFG_EMMC=1 KW_CFG_DMA_CYCLIC=1 KW_CFG_PL080_LLI=4)
endforeach()

# kw_dma_closed_on(<area> <ip>): behind kw_add_host_test(): which controller it is, for the source of the test.
# kw_add_host_test() 뒤 kw_dma_closed_on(<area> <ip>)으로 테스트 소스에 어떤 컨트롤러인지 알린다.
function(kw_dma_closed_on area ip)
  target_compile_definitions(t_${area}_c01 PRIVATE CLOSED_ON=${number_${ip}})
endfunction()
foreach(ip sim pl080 pl330 dma250)
  kw_add_host_test(dma_closed_${ip} ${closed_${ip}})
  kw_dma_closed_on(dma_closed_${ip} ${ip})
  kw_guard_controls(dma_closed_${ip} LAYERS DMA_ENTRY DMA_PASS DMA_ISSUE ALONE DMA_LIFE PATH DMA_ENTRY DMA_PASS DMA_ISSUE TEST ${closed_${ip}})
  foreach(control no_dma_entry no_dma_pass no_dma_issue no_dma_life blind)
    kw_dma_closed_on(dma_closed_${ip}_${control}_control ${ip})
  endforeach()
endforeach()

# Controls of what no layer stands for: the pass is left open behind a driver that has not asked; every transfer has the same pass; a
# stranger's call takes the pass away; the unit is not judged; a copy of a device passes for the device; a handler that does not look
# again; a driver that has forgotten the question.
# 어느 계층도 대신 막아 주지 않는 결함을 확인하는 대조군이다. 드라이버가 확인하지 않은 허가가 열린 채 남는 경우, 전송마다 같은
# 허가를 쓰는 경우, 다른 호출이 허가를 빼앗는 경우, 전송 단위를 검사하지 않는 경우, 장치 사본을 실제 장치로 인정하는 경우,
# 핸들러가 재검사하지 않는 경우, 드라이버가 검사를 빼먹는 경우다.
set(core ${KW_ROOT}/drivers/dma/dma_core.c)
function(kw_dma_closed_defect name ip file good bad)
  kw_dma_control(dma_closed_${name}_control ${file} "${good}" "${bad}" ${closed_${ip}})
  kw_dma_closed_on(dma_closed_${name}_control ${ip})
endfunction()
kw_dma_closed_defect(left_open sim ${core} "        c->pass = 0u;                           /* also behind a driver that has not used it */\n" "")
kw_dma_closed_defect(stranger sim ${core} "        const uint32_t pass = c->pass;\n" "        const uint32_t pass = c->pass;\n        c->pass = 0u;\n")
kw_dma_closed_defect(unit sim ${core} "wl <= 3u ? 1u << wl : 0u" "wl <= 3u ? 1u : 0u")
kw_dma_closed_defect(wrap sim ${core} "len == 0u || len - 1u > UINT32_MAX - at" "len == 0u")
kw_dma_closed_defect(empty sim ${core} "len == 0u || len - 1u > UINT32_MAX - at" "len - 1u > UINT32_MAX - at && len != 0u")
kw_dma_closed_defect(twin sim ${core} "DMA_LIFE, i < KW_DT_NUM_DEVICES && " "DMA_LIFE, ")
# The driver gets the words of the caller, which may change under it (PL080 has read them before it touches a register).
# 호출자의 워드를 드라이버에 직접 넘겨 처리 도중 바뀔 수 있게 한다. PL080은 레지스터 접근 전에 이미 읽는다.
foreach(ip sim pl330 dma250)
  kw_dma_closed_defect(copies_${ip} ${ip} ${core} "    x = &own;\n" "    (void)&own;\n")
endforeach()
kw_dma_closed_defect(again_pl330 pl330 ${KW_ROOT}/drivers/dma/pl330.c " || pl330_again(dev, c) != KW_OK" " || pl330_again(dev, c) == KW_DMA_BUSY")
kw_dma_closed_defect(again_dma250 dma250 ${KW_ROOT}/drivers/dma/dma250.c "dma250_again(dev, c, d->left[c] >> wl, wl) == KW_OK" "dma250_again(dev, c, d->left[c] >> wl, wl) <= KW_OK")
foreach(ip pl080 pl330 dma250)
  string(TOUPPER ${ip} up)
  kw_dma_closed_defect(asks_${ip} ${ip} ${KW_ROOT}/drivers/dma/${ip}.c "KW_DMA_ISSUE(${up}_ANY_CLOSED, dev, chan, x, wl, ${up}_CLOSED_LO, ${up}_CLOSED_HI)" "KW_OK")
  set(slots ${up}_SLOTS)
  if(ip STREQUAL dma250)
    set(slots KW_CFG_DMA_CHANNELS)
  endif()
  kw_dma_closed_defect(slot_${ip} ${ip} ${KW_ROOT}/drivers/dma/${ip}.c "KW_DMA_SLOT(${up}_ANY_CLOSED, dev, chan, ${slots})" "KW_OK")
  kw_dma_closed_defect(starts_${ip} ${ip} ${KW_ROOT}/drivers/dma/${ip}.c "KW_DMA_LIFE(${up}_ANY_CLOSED, dev, KW_DMA_LIFE_START)" "KW_OK")
  kw_dma_closed_defect(stops_${ip} ${ip} ${KW_ROOT}/drivers/dma/${ip}.c "KW_DMA_LIFE(${up}_ANY_CLOSED, dev, KW_DMA_LIFE_STOP)" "KW_OK")
endforeach()
