# Requests that leave the device, on the host without registers; and the same with an entry check that lets everything through:
# the device model has to see it.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)               # kw_dma_control()
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(on CONFIG KW_CFG_EMMC=1 KW_CFG_STORAGE=1)
set(ranges VARIANTS c01 SOURCES test_emmc_ranges.c mmc_fixture.c fake_fixture.c ${KW_ROOT}/tests/models/emmc_card_model.c
    ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage DTS full DT_OVERLAYS ${dir}/fake.overlay.dts)
kw_add_host_test(drv_mmc_ranges ${ranges} DEFINES MMC_STAND_IN=1 MMC_RANGES=1 ${on})
kw_add_host_test(drv_mmc_ranges_erase ${ranges} DEFINES MMC_STAND_IN=1 MMC_RANGES=1 ${on} KW_CFG_EMMC_ERASE=1)
kw_dma_control(drv_mmc_ranges_control ${KW_ROOT}/subsys/emmc/kw_emmc.c "block > limit || count > limit - block"
               "(block > limit && count == 0u)"
               ${ranges} DEFINES MMC_STAND_IN=1 MMC_RANGES=1 KW_SWEEP_MUTANT=2 ${on} KW_CFG_EMMC_ERASE=1)
foreach(area drv_mmc_ranges drv_mmc_ranges_erase drv_mmc_ranges_control)
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/tests/drivers/block)
endforeach()
