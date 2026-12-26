# The core of class mmc. No eMMC and no controller take part: the areas of the subsystem and of the drivers are in files of
# their own.
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(on KW_CFG_EMMC=1)

kw_add_host_test(drivers_mmc_core VARIANTS c01 SOURCES test_mmc_core.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts CONFIG ${on})

# A device that has no row in the generated table is taken for one that has: the test has to notice.
include(${KW_ROOT}/tests/drivers/planted.inc)
kw_add_host_test(drivers_mmc_core_row_control VARIANTS c01 SOURCES test_mmc_core.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts CONFIG ${on} EXPECT FAIL)
kw_planted_defect(host_drivers_mmc_core_row_control_c01 drivers/mmc/mmc_core.c
  "    const uint32_t row = mmc_row(host);\n    const struct kw_mmc_host *h;\n"
  "    const uint32_t row = mmc_row(host) % KW_DT_MMC_HOSTS;\n    const struct kw_mmc_host *h;\n")

# With the part of the class for hosts that have a DMA of their own.
kw_add_host_test(drivers_mmc_core_dma VARIANTS c01 SOURCES test_mmc_core.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts CONFIG ${on} KW_CFG_MMC_DMA=1)

kw_add_host_test(drivers_mmc_core_kernel VARIANTS c01 c02 c04 c02-swlock SOURCES test_mmc_core_kernel.c ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts CONFIG ${on})
