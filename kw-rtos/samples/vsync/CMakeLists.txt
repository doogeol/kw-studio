# Two independent virtual clocks on the QEMU board.
# QEMU 보드의 서로 독립적인 가상 시계 두 개를 사용한다.
if(KW_BOARD STREQUAL "qemu_m3_c16")
  kw_add_image(vsync COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc fmt
    SOURCES main.c CONFIG KW_CFG_DRIVER_MODEL=0 DT_OVERLAYS frames.overlay.dts)
endif()
