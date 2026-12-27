# The serial class, the console and the driver of the model UART on the real kernel, with the rings in several sizes.
# 실제 커널에서 링 버퍼 크기를 바꿔 가며 serial 클래스와 콘솔, 모델 UART 드라이버를 검사한다.
set(serial
  SOURCES     ${CMAKE_CURRENT_SOURCE_DIR}/test_serial.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c
              ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/serial.overlay.dts)
kw_add_host_test(drv_serial       VARIANTS c01 c04 ${serial})
kw_add_host_test(drv_serial_rings VARIANTS c01 c04 ${serial} CONFIG KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=16)
kw_add_host_test(drv_serial_tx2   VARIANTS c01 c04 ${serial} CONFIG KW_CFG_SERIAL_TX_RING=2)
# On a derived chip whose ports lie elsewhere.
# 포트 위치가 다른 파생 칩에서 실행한다.
kw_add_host_test(drv_serial_moved_suite VARIANTS c01 ${serial} ${KW_ROOT}/tests/drivers/derived/moved_serial.overlay.dts)
kw_add_host_test(drv_serial_tx4   VARIANTS c04     ${serial} CONFIG KW_CFG_SERIAL_RX_RING=16 KW_CFG_SERIAL_TX_RING=4)

# The two paths of the class that wait, in every interleaving: a model, with its own planted mistakes.
# 클래스에서 대기하는 두 경로가 엇갈리는 모든 순서를 검사한다. 일부러 오류도 넣어 둔 모델이다.
add_test(NAME tool.serial_wait_model COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/tx_wait_model.py)
set_tests_properties(tool.serial_wait_model PROPERTIES LABELS tool TIMEOUT 600)
