# Page doc/trigger.md. The program needs two lines that are free on the chip: one overlay for each kind of machine.
# doc/trigger.md 페이지다. 칩에 남는 라인 두 개가 필요해 머신 종류마다 오버레이를 하나 둔다.
set(chip ${KW_ROOT}/samples/trig_vsync/sim.overlay.dts)
if("mps2" IN_LIST KW_SOC_CHAIN)
  set(chip ${KW_ROOT}/samples/trig_vsync/mps2.overlay.dts)
elseif(KW_DOC_QEMU_SMP)
  set(chip ${CMAKE_CURRENT_SOURCE_DIR}/snip/trig.qemu.overlay.dts)
elseif("emu_m0" IN_LIST KW_SOC_CHAIN)
  set(chip ${CMAKE_CURRENT_SOURCE_DIR}/snip/trig.emu.overlay.dts)
endif()
kw_doc_snippet(trig COMPONENTS trig CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_HANDLER_STACK_SIZE=1024 DT_OVERLAYS ${chip})
