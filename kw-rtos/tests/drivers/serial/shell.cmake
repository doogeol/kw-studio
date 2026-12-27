# A shell over the serial class, with and without rings.
# serial 클래스 위에서 링 버퍼를 쓸 때와 쓰지 않을 때의 셸을 검사한다.
set(shell
  SOURCES     ${CMAKE_CURRENT_SOURCE_DIR}/test_serial_shell.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c
              ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS  ${KW_TEST_COMPONENTS}
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/serial.overlay.dts)
kw_add_host_test(drv_serial_shell       VARIANTS c01 c04 ${shell} CONFIG KW_CFG_SERIAL_RX_RING=64)
kw_add_host_test(drv_serial_shell_rings VARIANTS c01     ${shell} CONFIG KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=64)
