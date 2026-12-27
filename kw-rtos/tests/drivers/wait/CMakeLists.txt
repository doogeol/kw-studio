# The test compiles drivers/core/kw_drv_wait.c itself, with registers and a delay of its own (see there).
# 테스트가 자체 레지스터와 지연 함수를 사용해 drivers/core/kw_drv_wait.c를 직접 컴파일한다. 해당 파일을 참조한다.
kw_add_host_test(drivers_wait SOURCES test_drv_wait.c ${KW_TEST_POOL})
