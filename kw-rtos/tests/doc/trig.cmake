# Page doc/trigger.md. The program needs two lines that are free on the chip: one overlay for each kind of machine.
set(chip ${KW_ROOT}/samples/trig_vsync/sim.overlay.dts)
if("mps2" IN_LIST KW_SOC_CHAIN)
  set(chip ${KW_ROOT}/samples/trig_vsync/mps2.overlay.dts)
elseif("emu_m0" IN_LIST KW_SOC_CHAIN)
  set(chip ${CMAKE_CURRENT_SOURCE_DIR}/snip/trig.emu.overlay.dts)
endif()
kw_doc_snippet(trig COMPONENTS trig CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_HANDLER_STACK_SIZE=1024 DT_OVERLAYS ${chip})
