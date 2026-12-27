# The model of the APB UART of Arm's CMSDK.
# Arm CMSDK의 APB UART 모델
kw_add_host_test(model_cmsdk_uart VARIANTS c01 SOURCES test_cmsdk_uart_model.c cmsdk_uart_model.c kw_regfile.c ${KW_TEST_STUB_KERNEL}
                 COMPONENTS arch soc)
