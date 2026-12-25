# Work in step with the frames of a display (kw/kw_trig.h, doc/trigger.md). Needs two interrupt lines that are free on the
# chip: <chip>.overlay.dts names them, for the chip itself or for the one that it is derived from.
#
# On the host, board sim, tests/doc/samples.cmake builds vsync.c with a main() for the computer.
# KW_CFG_HANDLER_STACK_SIZE: the line of the soft stage is one more level of handlers.
foreach(soc ${KW_SOC_CHAIN})
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${soc}.overlay.dts)
    # doc:begin image
    kw_add_image(trig_vsync COMPONENTS kernel work trig arch arch_kernel arch_common soc board boot libc crc fmt print
                 SOURCES main.c vsync.c DT_DEVICES early DT_OVERLAYS ${soc}.overlay.dts
                 CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_HANDLER_STACK_SIZE=1024)
    # doc:end image
    break()
  endif()
endforeach()
