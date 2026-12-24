# The simulated bus itself, the kernel stand-in and the register file of the models: what every driver test relies on.
kw_add_host_test(drivers_bus VARIANTS c01
  SOURCES test_sim_bus.c ${KW_TEST_STUB_KERNEL} ${KW_ROOT}/tests/models/kw_regfile.c COMPONENTS arch soc)
