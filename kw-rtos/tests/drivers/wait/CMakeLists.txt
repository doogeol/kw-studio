# The test compiles drivers/core/kw_drv_wait.c itself, with registers and a delay of its own (see there).
kw_add_host_test(drivers_wait SOURCES test_drv_wait.c ${KW_TEST_POOL})
