# The serial class, the console and the driver of the model UART on the real kernel, with the rings in several sizes.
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
kw_add_host_test(drv_serial_moved_suite VARIANTS c01 ${serial} ${KW_ROOT}/tests/drivers/derived/moved_serial.overlay.dts)
kw_add_host_test(drv_serial_tx4   VARIANTS c04     ${serial} CONFIG KW_CFG_SERIAL_RX_RING=16 KW_CFG_SERIAL_TX_RING=4)

# The two paths of the class that wait, in every interleaving: a model, with its own planted mistakes.
add_test(NAME tool.serial_wait_model COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/tx_wait_model.py)
set_tests_properties(tool.serial_wait_model PROPERTIES LABELS tool TIMEOUT 600)
