# The model of register-described clocks (kw,reg-clocks), alone.
kw_add_host_test(model_clk_reg VARIANTS c01 SOURCES test_clk_reg_model.c clk_reg_model.c ${KW_TEST_STUB_KERNEL}
  COMPONENTS arch soc)
