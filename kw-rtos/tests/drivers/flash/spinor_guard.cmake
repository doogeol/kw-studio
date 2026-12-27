# The guards of kw/spinor.h. The test includes the source.
# kw/spinor.h의 보호 검사를 확인한다. 테스트가 소스를 포함한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(test VARIANTS c01 SOURCES test_spinor_guard.c ${KW_ROOT}/tests/models/nor_chip_model.c ${KW_TEST_STUB_KERNEL}
         COMPONENTS arch soc guard DTS none)
kw_add_host_test(drivers_spinor_guard ${test})
kw_add_host_test(drivers_spinor_guard_small ${test} CONFIG KW_CFG_STORAGE_GUARD=1)
kw_guard_controls(drivers_spinor_guard LAYERS SPINOR_L1 SPINOR_L2 SPINOR_L4 SEAL LATCH MEM_M1 PATH SPINOR_L2 SPINOR_L4 TEST ${test})
