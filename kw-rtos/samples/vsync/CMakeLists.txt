# Two independent virtual clocks on the QEMU board.
# QEMU 보드의 서로 독립적인 가상 시계 두 개를 사용한다.
if(KW_BOARD STREQUAL "qemu_m3_c16")
  kw_add_image(vsync COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc fmt
    SOURCES main.c CONFIG KW_CFG_DRIVER_MODEL=0 DT_OVERLAYS frames.overlay.dts)
  foreach(image vblank vblank_cpu)
    kw_add_image(${image} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc fmt
      SOURCES vblank.c CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_TRIG=1 KW_CFG_HANDLER_STACK_SIZE=1024
      DT_OVERLAYS frames.overlay.dts vblank.overlay.dts)
  endforeach()
  get_property(cpu_targets GLOBAL PROPERTY KW_SET_vblank_cpu_TARGETS)
  foreach(t ${cpu_targets})
    target_compile_definitions(${t} PRIVATE VBLANK_QUEUE=0)
  endforeach()
endif()
