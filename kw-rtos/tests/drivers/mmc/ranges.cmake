# Requests that leave the device, and the guards of the subsystem one by one (kw/guard.h), on the host without registers. The
# controls take one layer out: the test has to notice, and nothing may get through; without entry and issue check and without the
# door of drivers/mmc the device model has to see it. The test compiles the subsystem itself, to reach the last check.
# 레지스터 없는 호스트에서 장치 범위를 벗어나는 요청과 서브시스템의 보호 검사(kw/guard.h)를 하나씩 시험한다. 대조군은 한 단계를
# 뺀다. 테스트는 이를 감지해야 하며 어떤 요청도 통과하면 안 된다. 진입 검사, 전송 직전 검사와 drivers/mmc의 진입점을 모두 빼면
# 장치 모델까지 요청이 전달되어야 한다. 마지막 검사에 접근하려고 테스트가 서브시스템을 직접 컴파일한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(on KW_CFG_EMMC=1 KW_CFG_STORAGE=1)
set(test VARIANTS c01 SOURCES test_emmc_ranges.c test_emmc_guard.c mmc_fixture.c fake_fixture.c ${KW_ROOT}/tests/models/emmc_card_model.c
    ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage DTS full DT_OVERLAYS ${dir}/fake.overlay.dts)
set(layers EMMC_L1 EMMC_READ2 EMMC_BUF EMMC_L2 EMMC_L4 EMMC_MODE EMMC_CARD SEAL LATCH)
kw_add_host_test(drv_mmc_ranges ${test} CONFIG ${on})
kw_add_host_test(drv_mmc_ranges_erase ${test} CONFIG ${on} KW_CFG_EMMC_ERASE=1 KW_CFG_EMMC_RELIABLE=1)
kw_add_host_test(drv_mmc_ranges_small ${test} CONFIG ${on} KW_CFG_EMMC_ERASE=1 KW_CFG_STORAGE_GUARD=1)
kw_add_host_test(drv_mmc_ranges_no_latch ${test} CONFIG ${on} KW_CFG_EMMC_ERASE=1 KW_CFG_STORAGE_GUARD_LATCH=0)
kw_guard_controls(drv_mmc_ranges LAYERS ${layers} ALONE POLICY PATH EMMC_L2 EMMC_L4 MMC_WIRE TEST ${test} CONFIG ${on} KW_CFG_EMMC_ERASE=1)
# Without both checks of the subsystem the door stops everything that leaves the device: it is a layer of its own.
# 서브시스템의 두 검사가 모두 없어도 진입점이 장치 범위를 벗어나는 모든 요청을 막는다. 독립된 보호 단계다.
kw_add_host_test(drv_mmc_ranges_subsystem_control ${test} CONFIG ${on} KW_CFG_EMMC_ERASE=1
  DEFINES KW_SWEEP_MUTANT=1 "KW_GUARD_MUT=KW_GUARD_BIT(EMMC_L2)+KW_GUARD_BIT(EMMC_L4)" EXPECT FAIL)
set(areas drv_mmc_ranges drv_mmc_ranges_erase drv_mmc_ranges_small drv_mmc_ranges_no_latch drv_mmc_ranges_blind_control
    drv_mmc_ranges_subsystem_control)
foreach(layer ${layers} POLICY)
  string(TOLOWER ${layer} layer)
  list(APPEND areas drv_mmc_ranges_no_${layer}_control)
endforeach()
foreach(area ${areas})
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/tests/drivers/block)
  target_compile_definitions(t_${area}_c01 PRIVATE MMC_STAND_IN=1 MMC_RANGES=1)
  get_target_property(files host_${area}_c01.normal SOURCES)
  set(kept ${files})
  list(FILTER kept EXCLUDE REGEX "/subsys/emmc/kw_emmc(_erase|_storage)?[.]c$")
  if(kept STREQUAL files)
    message(FATAL_ERROR "${area}: the driver set has no source of subsys/emmc")
  endif()
  set_property(TARGET host_${area}_c01.normal PROPERTY SOURCES ${kept})
endforeach()

# The protection of the boot areas by the device.
# 장치에 의한 부팅 영역 보호
kw_add_host_test(drv_mmc_boot_wp VARIANTS c01 SOURCES test_emmc_boot_wp.c mmc_fixture.c fake_fixture.c
  ${KW_ROOT}/tests/models/emmc_card_model.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage DTS full
  DT_OVERLAYS ${dir}/fake.overlay.dts DEFINES MMC_STAND_IN=1 MMC_BOOT_WP=1 CONFIG ${on} KW_CFG_EMMC_ERASE=1 KW_CFG_EMMC_BOOT_WP=1)
target_include_directories(t_drv_mmc_boot_wp_c01 PRIVATE ${KW_ROOT}/tests/drivers/block)
