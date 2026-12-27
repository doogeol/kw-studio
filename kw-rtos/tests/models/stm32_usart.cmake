# The model of the USART of the STM32F2.
# STM32F2의 USART 모델
kw_add_host_test(model_stm32_usart VARIANTS c01 SOURCES test_stm32_usart_model.c stm32_usart_model.c kw_regfile.c ${KW_TEST_STUB_KERNEL}
                 COMPONENTS arch soc)
