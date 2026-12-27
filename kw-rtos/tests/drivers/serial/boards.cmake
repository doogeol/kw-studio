# One application on a base board and on boards derived from it: the overlays say what differs, no C file does.
# 같은 애플리케이션을 기본 보드와 여기서 파생된 보드에서 실행한다. 차이는 오버레이에만 적고 C 파일에는 적지 않는다.
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(serial VARIANTS c01
  SOURCES     ${dir}/test_serial_boards.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc
  DTS         full
  CONFIG      KW_CFG_SERIAL_RX_RING=16)
set(base DT_OVERLAYS ${dir}/boards/base.overlay.dts)
kw_add_host_test(drv_serial_base   ${serial} ${base} DEFINES CHIP_HAS_ERRATUM=0 CONSOLE_CLOCK=0)
kw_add_host_test(drv_serial_second ${serial} ${base} ${dir}/boards/second.overlay.dts DEFINES CHIP_HAS_ERRATUM=0 CONSOLE_CLOCK=0)
kw_add_host_test(drv_serial_rev    ${serial} ${base} ${dir}/boards/rev.overlay.dts DEFINES CHIP_HAS_ERRATUM=1 CONSOLE_CLOCK=0)
kw_add_host_test(drv_serial_moved  ${serial} ${base} ${dir}/boards/moved.overlay.dts DEFINES CHIP_HAS_ERRATUM=0 CONSOLE_CLOCK=2)
kw_add_host_test(drv_serial_silent ${serial} ${base} ${dir}/boards/silent.overlay.dts)
# Negative control: the later revision of the chip on a board that does not say so. No byte leaves.
# 음성 대조군이다. 최신 리비전 칩을 썼지만 보드에 이를 표시하지 않았다. 한 바이트도 나가지 않는다.
kw_add_host_test(drv_serial_rev_control ${serial} ${base} EXPECT FAIL DEFINES CHIP_HAS_ERRATUM=1 CONSOLE_CLOCK=0)

# With its last port a board loses the whole class.
# 보드에서 마지막 포트를 빼면 클래스 전체도 빠진다.
get_target_property(files host_drv_serial_silent_c01.normal SOURCES)
if(files MATCHES "${KW_ROOT}/drivers/serial/")
  message(FATAL_ERROR "drv_serial_silent has no serial device, but compiles the class: ${files}")
endif()
