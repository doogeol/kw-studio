# The RAM disk of kw/blockdev.h, without the driver model. The test includes the source.
# 드라이버 모델을 쓰지 않는 kw/blockdev.h의 RAM 디스크다. 테스트가 소스를 포함한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(test VARIANTS c01 SOURCES test_ramdisk_guard.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc guard)
kw_add_host_test(drivers_ramdisk_guard ${test})
kw_add_host_test(drivers_ramdisk_guard_small ${test} CONFIG KW_CFG_STORAGE_GUARD=1)
kw_guard_controls(drivers_ramdisk_guard LAYERS RAMDISK_L1 RAMDISK_L2 RAMDISK_L4 SEAL LATCH MEM_M1 PATH RAMDISK_L2 RAMDISK_L4 TEST ${test})
