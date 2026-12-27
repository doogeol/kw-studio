# The driver of the UART of Arm's CMSDK on the real kernel, without rings and with them.
# 실제 커널에서 링 버퍼가 없을 때와 있을 때 Arm CMSDK UART 드라이버를 검사한다.
set(cmsdk VARIANTS c01 c04
  SOURCES     ${CMAKE_CURRENT_SOURCE_DIR}/test_cmsdk_uart.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/cmsdk_uart_model.c
              ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/cmsdk.overlay.dts)
kw_add_host_test(drv_cmsdk_uart       ${cmsdk})
kw_add_host_test(drv_cmsdk_uart_rings ${cmsdk} CONFIG KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=16)
