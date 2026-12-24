# The model of the invented UART.
kw_add_host_test(model_xuart VARIANTS c01 SOURCES test_xuart_model.c xuart_model.c kw_regfile.c ${KW_TEST_STUB_KERNEL}
                 COMPONENTS arch soc)
