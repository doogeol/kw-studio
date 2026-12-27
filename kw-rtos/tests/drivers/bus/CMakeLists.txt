# The simulated bus itself, the kernel stand-in and the register file of the models: what every driver test relies on.
# 모든 드라이버 테스트가 사용하는 시뮬레이션 버스 자체, 커널 대역, 모델의 레지스터 집합
kw_add_host_test(drivers_bus VARIANTS c01
  SOURCES test_sim_bus.c ${KW_TEST_STUB_KERNEL} ${KW_ROOT}/tests/models/kw_regfile.c COMPONENTS arch soc)
