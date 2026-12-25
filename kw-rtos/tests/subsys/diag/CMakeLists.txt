# Component mline, and component diag in three ways: switched off, all of it on, and the calls of the kernel into it.
kw_add_host_test(mline SOURCES test_mline.c)
kw_add_host_test(diag SOURCES test_diag_off.c)
set(on KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=4 KW_CFG_COUNTERS=1 KW_CFG_CRASH_RECORD=1 KW_CFG_SUPERVISE=1 KW_CFG_RECOVERY=1
       KW_CFG_DIAG_SHELL=1 KW_CFG_XFER=1)
kw_add_host_test(diag_on SOURCES test_diag_on.c ${KW_TEST_POOL} COMPONENTS ${KW_TEST_COMPONENTS}
  WITHOUT KW_CFG_SYS_WORKQ_STACK_SIZE CONFIG ${on} KW_CFG_SYS_WORKQ_STACK_SIZE=2304)     # what recovery and files need
# Without the component: the test brings the functions that the kernel calls.
kw_add_host_test(diag_calls SOURCES test_diag_calls.c COMPONENTS kernel work arch arch_kernel arch_common soc
  CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=1 KW_CFG_CRASH_RECORD=1)
# The identity block and the command version.
kw_add_host_test(ident SOURCES test_ident.c VARIANTS c01 COMPONENTS ${KW_TEST_COMPONENTS}
  CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_DIAG_SHELL=1 KW_CFG_BOOT_VERSION=0xFEDCBA98)
# The command status. The test stands in for the crash record, supervision and the boot information: their sources are taken
# out of the set. module.overlay.dts brings a device without a driver.
kw_add_host_test(status SOURCES test_status.c ${KW_TEST_POOL} VARIANTS c01 c02 c04 c02-swlock COMPONENTS ${KW_TEST_COMPONENTS} boot
  DTS full DT_OVERLAYS ${KW_ROOT}/tests/subsys/module/module.overlay.dts DT_MODULES moddev
  CONFIG KW_CFG_IMAGE_INFO=1 KW_CFG_DIAG_SHELL=1 KW_CFG_COUNTERS=1 KW_CFG_MEM_STATS=1 KW_CFG_SUPERVISE=1 KW_CFG_CRASH_RECORD=1
         KW_CFG_SYS_HEAP=1 KW_CFG_BOOT=1 KW_CFG_DRIVER_MODULES=1)
foreach(kw_variant c01 c02 c04 c02_swlock)
  get_target_property(kw_files host_status_${kw_variant}.normal SOURCES)
  list(FILTER kw_files EXCLUDE REGEX "/(kw_sup|kw_crash|kw_boot)[.]c$")
  set_property(TARGET host_status_${kw_variant}.normal PROPERTY SOURCES ${kw_files})
endforeach()
