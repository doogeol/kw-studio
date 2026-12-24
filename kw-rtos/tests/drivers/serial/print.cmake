# The print functions of kw/fmt.h on the serial class: every text of the formatter from two threads at once.
set(print
  SOURCES     ${CMAKE_CURRENT_SOURCE_DIR}/test_print.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c
              ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc fmt print err
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/serial.overlay.dts)
kw_add_host_test(drv_print       VARIANTS c01 c04 ${print})
kw_add_host_test(drv_print_rings VARIANTS c01 c04 ${print} CONFIG KW_CFG_SERIAL_TX_RING=16)
# Negative control: the same lines without the lock around a whole call. The test has to notice that they mix.
kw_add_host_test(drv_print_control VARIANTS c04 EXPECT FAIL ${print} DEFINES PRINT_WITHOUT_LOCK)
