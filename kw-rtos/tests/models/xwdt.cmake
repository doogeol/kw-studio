# The model of the invented watchdog, alone.
kw_add_host_test(model_xwdt VARIANTS c01 COMPONENTS arch soc
  SOURCES test_xwdt_model.c xwdt_model.c clk_reg_model.c kw_regfile.c ${KW_TEST_STUB_KERNEL})
