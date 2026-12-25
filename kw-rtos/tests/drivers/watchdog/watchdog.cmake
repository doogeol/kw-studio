# Class watchdog, its driver xwdt and the feeder thread. The tests bring what the component boot reports (wdhelp.c).
set(models ${KW_ROOT}/tests/models)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(hw ${models}/xwdt_model.c ${models}/clk_reg_model.c ${models}/kw_regfile.c)

# On the stand-in of the kernel: one host thread, handlers at exact places.
set(stub VARIANTS c01 COMPONENTS arch soc DTS full SOURCES test_wdt.c ${hw} ${KW_TEST_STUB_KERNEL}
    DT_OVERLAYS ${dir}/wdt.overlay.dts ${dir}/loadable.overlay.dts DT_MODULES wdmod
    CONFIG KW_CFG_BOOT=1 KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_wdt ${stub})
kw_add_host_test(drivers_wdt_nowayout ${stub} KW_CFG_WDT_NOWAYOUT=1)

# On the kernel: the feeder.
set(kernel COMPONENTS kernel work arch arch_kernel arch_common soc DTS full DT_OVERLAYS ${dir}/wdt.overlay.dts
    SOURCES test_wdt_kernel.c ${hw} ${KW_TEST_POOL} CONFIG KW_CFG_BOOT=1 KW_CFG_WDT_SERVICE=1)
kw_add_host_test(drivers_wdt_service VARIANTS c01 c02 c04 c01t c04t c02-swlock ${kernel})
kw_add_host_test(drivers_wdt_service_100hz VARIANTS c01 WITHOUT KW_CFG_TICK_HZ ${kernel} KW_CFG_TICK_HZ=100)
kw_add_host_test(drivers_wdt_no_feeder VARIANTS c01 ${kernel} DEFINES NO_FEEDER)

# Negative control: without the lock a feed from a handler splits the two writes that stop the watchdog.
include(${KW_ROOT}/tests/drivers/planted.inc)
kw_add_host_test(drivers_wdt_control ${stub} EXPECT FAIL)
kw_planted_defect(host_drivers_wdt_control_c01 drivers/watchdog/xwdt.c "kw_drv_spin_lock(&d->lock)" "((void)d, 0u)"
  "kw_drv_spin_unlock(&d->lock, key)" "(void)key")
