# One application on a base board and on boards derived from it: the overlays say what differs, no C file does.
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
kw_add_host_test(drv_serial_rev_control ${serial} ${base} EXPECT FAIL DEFINES CHIP_HAS_ERRATUM=1 CONSOLE_CLOCK=0)

# With its last port a board loses the whole class.
get_target_property(files host_drv_serial_silent_c01.normal SOURCES)
if(files MATCHES "${KW_ROOT}/drivers/serial/")
  message(FATAL_ERROR "drv_serial_silent has no serial device, but compiles the class: ${files}")
endif()
