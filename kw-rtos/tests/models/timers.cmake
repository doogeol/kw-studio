# The models of timers, alone: xtimer, SysTick, CLINT.
kw_add_host_test(model_timers VARIANTS c01 COMPONENTS arch soc
  SOURCES test_timer_models.c xtimer_model.c systick_model.c clint_model.c clk_reg_model.c kw_regfile.c ${KW_TEST_STUB_KERNEL})
