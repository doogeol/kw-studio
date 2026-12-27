# The model of register-described clocks (kw,reg-clocks), alone.
# 레지스터로 기술한 클록(kw,reg-clocks) 모델만 따로 검사한다.
kw_add_host_test(model_clk_reg VARIANTS c01 SOURCES test_clk_reg_model.c clk_reg_model.c ${KW_TEST_STUB_KERNEL}
  COMPONENTS arch soc)
