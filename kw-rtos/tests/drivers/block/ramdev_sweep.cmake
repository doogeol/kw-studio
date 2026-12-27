# Requests that leave the RAM disk of driver ramdev, and the same without each of its checks. The test compiles the driver itself, to
# reach the last check.
# ramdev 드라이버의 RAM 디스크 범위를 벗어나는 요청을 검사한다. 각 검사를 하나씩 뺀 상태에서도 같은 요청을 보낸다. 마지막 검사까지
# 도달하도록 테스트가 드라이버를 직접 컴파일한다.
set(sweep VARIANTS c01 SOURCES test_ramdev_sweep.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
    DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/ramdev_sweep.overlay.dts CONFIG KW_CFG_RAMDISK_BYTES=8192)
include(${KW_ROOT}/tests/harness/guard_controls.inc)
kw_add_host_test(drivers_ramdev_sweep ${sweep})
kw_guard_controls(drivers_ramdev_sweep LAYERS RAMDEV_L2 RAMDEV_L4 LATCH MEM_M1 PATH RAMDEV_L2 RAMDEV_L4 TEST ${sweep})
foreach(area drivers_ramdev_sweep drivers_ramdev_sweep_blind_control drivers_ramdev_sweep_no_ramdev_l2_control
        drivers_ramdev_sweep_no_ramdev_l4_control drivers_ramdev_sweep_no_latch_control drivers_ramdev_sweep_no_mem_m1_control)
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/drivers)
  get_target_property(files host_${area}_c01.normal SOURCES)
  list(FILTER files EXCLUDE REGEX "/drivers/block/ramdev[.]c$")
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${files})
endforeach()
