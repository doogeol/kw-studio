# The model of the invented watchdog, alone.
# 가상 watchdog 모델만 따로 검사한다.
kw_add_host_test(model_xwdt VARIANTS c01 COMPONENTS arch soc
  SOURCES test_xwdt_model.c xwdt_model.c clk_reg_model.c kw_regfile.c ${KW_TEST_STUB_KERNEL})
