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
# The log. log_bare: without the work queue, so nothing is output unless somebody asks for it, and with the smallest ring.
# log_keep: the source of the log is part of the test.
kw_add_host_test(log SOURCES test_log.c ${KW_TEST_POOL} VARIANTS c01 c02 c04 c01t c04t c01-up c02-swlock c04-swlock
  COMPONENTS ${KW_TEST_COMPONENTS} CONFIG KW_CFG_LOG_LEVEL=4)
set(small COMPONENTS kernel arch arch_kernel arch_common soc crc mline diag
  WITHOUT KW_CFG_WORKQ KW_CFG_SYS_WORKQ_STACK_SIZE KW_CFG_MODULES KW_CFG_FS KW_CFG_SHELL KW_CFG_FW)
set(off KW_CFG_WORKQ=0 KW_CFG_MODULES=0 KW_CFG_FS=0 KW_CFG_SHELL=0 KW_CFG_FW=0)
kw_add_host_test(log_bare SOURCES test_log.c ${KW_TEST_POOL} VARIANTS c01 c04 ${small}
  CONFIG ${off} KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_RING=128)
kw_add_host_test(log_keep SOURCES test_log_keep.c VARIANTS c01 ${small}
  CONFIG ${off} KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_KEEP=1 KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_RING=256)
get_target_property(kw_files host_log_keep_c01.normal SOURCES)
list(FILTER kw_files EXCLUDE REGEX "/kw_log[.]c$")
set_property(TARGET host_log_keep_c01.normal PROPERTY SOURCES ${kw_files})
# The log with the module loader, output by the work queue or by the threads that log, and on the model of a UART.
foreach(kw_sync 0 1)
  kw_add_host_test(log_module_${kw_sync} SOURCES test_log_module.c ${KW_TEST_POOL} VARIANTS c01 c02 c02-swlock
    COMPONENTS ${KW_TEST_COMPONENTS} CONFIG KW_CFG_LOG_LEVEL=3 KW_CFG_LOG_SYNC=${kw_sync})
endforeach()
kw_add_host_test(log_serial VARIANTS c01 c04
  SOURCES test_log_serial.c ${KW_TEST_POOL} ${KW_ROOT}/tests/models/xuart_model.c ${KW_ROOT}/tests/models/kw_regfile.c
  COMPONENTS ${KW_TEST_COMPONENTS} DTS full DT_OVERLAYS ${KW_ROOT}/tests/drivers/serial/serial.overlay.dts
  CONFIG KW_CFG_LOG_LEVEL=3 KW_CFG_LOG_RING=4096 KW_CFG_DIAG_SHELL=1 KW_CFG_IMAGE_INFO=1 KW_CFG_SERIAL_RX_RING=64 KW_CFG_SERIAL_TX_RING=16)
# The checked transfer. The same program is the device of tests/tools/test_xfer_host.py: real code at the other end of a pipe.
kw_add_host_test(xfer SOURCES test_xfer.c COMPONENTS kernel work arch arch_kernel arch_common soc crc fmt err mline shell diag
  WITHOUT KW_CFG_MODULES KW_CFG_FS CONFIG KW_CFG_SHELL=1 KW_CFG_XFER=1 KW_CFG_MODULES=0 KW_CFG_FS=0)
add_test(NAME xfer.link COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/tools/test_xfer_host.py --program $<TARGET_FILE:t_xfer_c01>)
set_tests_properties(xfer.link PROPERTIES LABELS area-xfer RESOURCE_LOCK kw_host TIMEOUT 2400)
