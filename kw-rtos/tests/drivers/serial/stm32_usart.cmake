# The driver of the USART of the STM32F2 on the real kernel, without rings and with them.
# 실제 커널에서 링 버퍼를 쓸 때와 쓰지 않을 때의 STM32F2 USART 드라이버를 시험한다.
set(usart VARIANTS c01 c04
  SOURCES     ${CMAKE_CURRENT_SOURCE_DIR}/test_stm32_usart.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/stm32_usart_model.c
              ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS  kernel work arch arch_kernel arch_common soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/stm32_usart.overlay.dts)
kw_add_host_test(drivers_stm32_usart       ${usart})
kw_add_host_test(drivers_stm32_usart_rings ${usart} CONFIG KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=16)
