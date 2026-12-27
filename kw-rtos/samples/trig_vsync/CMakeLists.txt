# Work in step with the frames of a display (kw/kw_trig.h, doc/trigger.md). Needs two interrupt lines that are free on the
# chip: <chip>.overlay.dts names them, for the chip itself or for the one that it is derived from.
# 디스플레이 프레임에 맞춰 작업한다(kw/kw_trig.h, doc/trigger.md). 칩에서 사용하지 않는 인터럽트 라인 두 개가 필요하다. 해당
# 칩이나 기반 칩의 <chip>.overlay.dts에서 지정한다.
#
# On the host, board sim, tests/doc/samples.cmake builds vsync.c with a main() for the computer.
# KW_CFG_HANDLER_STACK_SIZE: the line of the soft stage is one more level of handlers.
# 호스트의 sim 보드에서는 tests/doc/samples.cmake가 컴퓨터용 main()과 함께 vsync.c를 빌드한다. 소프트 단계 라인 때문에 핸들러가 한
# 단계 더 중첩되므로 KW_CFG_HANDLER_STACK_SIZE에 반영한다.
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
