# The core of class mmc. No eMMC and no controller take part: the areas of the subsystem and of the drivers are in files of
# their own.
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(on KW_CFG_EMMC=1)

kw_add_host_test(drivers_mmc_core VARIANTS c01 SOURCES test_mmc_core.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts DT_MODULES mmcmod CONFIG ${on} KW_CFG_DRIVER_MODULES=1)

# With the part of the class for hosts that have a DMA of their own.
kw_add_host_test(drivers_mmc_core_dma VARIANTS c01 SOURCES test_mmc_core.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts DT_MODULES mmcmod CONFIG ${on} KW_CFG_MMC_DMA=1 KW_CFG_DRIVER_MODULES=1)

kw_add_host_test(drivers_mmc_core_kernel VARIANTS c01 c02 c04 c02-swlock SOURCES test_mmc_core_kernel.c ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc
  DTS full DT_OVERLAYS ${dir}/mmc_core.overlay.dts DT_MODULES mmcmod CONFIG ${on} KW_CFG_DRIVER_MODULES=1)
