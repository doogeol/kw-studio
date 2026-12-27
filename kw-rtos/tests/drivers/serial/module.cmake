# A serial driver in a loadable module: threads that use the port while the driver comes and goes.
# 적재 가능한 모듈의 직렬 드라이버다. 드라이버가 들어오고 나가는 동안 스레드가 포트를 사용한다.
kw_add_host_test(drv_serial_module VARIANTS c01 c04
  SOURCES     ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c ${KW_ROOT}/tests/models/kw_regfile.c
              ${CMAKE_CURRENT_SOURCE_DIR}/test_serial_module.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/module.overlay.dts
  DT_MODULES  muart
  CONFIG      KW_CFG_DRIVER_MODULES=1 KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=16)
