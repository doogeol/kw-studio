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
