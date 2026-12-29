# Class watchdog, its driver xwdt and the feeder thread. The tests bring what the component boot reports (wdhelp.c).
# watchdog 클래스와 xwdt 드라이버, 갱신 스레드다. boot 구성 요소가 보고하는 정보는 테스트가 제공한다(wdhelp.c).
set(models ${KW_ROOT}/tests/models)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(hw ${models}/xwdt_model.c ${models}/clk_reg_model.c ${models}/kw_regfile.c)

# On the stand-in of the kernel: one host thread, handlers at exact places.
# 커널 대역에서 호스트 스레드 하나를 쓰고 정확한 지점에서 핸들러를 실행한다.
set(stub VARIANTS c01 COMPONENTS arch soc DTS full SOURCES test_wdt.c ${hw} ${KW_TEST_STUB_KERNEL}
    DT_OVERLAYS ${dir}/wdt.overlay.dts ${dir}/loadable.overlay.dts DT_MODULES wdmod
    CONFIG KW_CFG_BOOT=1 KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_wdt ${stub})
kw_add_host_test(drivers_wdt_nowayout ${stub} KW_CFG_WDT_NOWAYOUT=1)

# On the kernel: the feeder.
# 커널에서 갱신 스레드를 검사한다.
set(kernel COMPONENTS kernel work arch arch_kernel arch_common soc DTS full DT_OVERLAYS ${dir}/wdt.overlay.dts
    EXTRA_DEVICE watchdog SOURCES test_wdt_kernel.c ${hw} ${KW_TEST_POOL} CONFIG KW_CFG_BOOT=1 KW_CFG_WDT_SERVICE=1)
kw_add_host_test(drivers_wdt_service VARIANTS c01 c02 c04 c01t c04t c02-swlock ${kernel})
kw_add_host_test(drivers_wdt_service_100hz VARIANTS c01 WITHOUT KW_CFG_TICK_HZ ${kernel} KW_CFG_TICK_HZ=100)
kw_add_host_test(drivers_wdt_no_feeder VARIANTS c01 ${kernel} DEFINES NO_FEEDER)

# Negative control: without the lock a feed from a handler splits the two writes that stop the watchdog.
# 음성 대조군이다. 잠금이 없으면 핸들러의 갱신이 watchdog을 멈추는 두 쓰기 사이에 끼어든다.
include(${KW_ROOT}/tests/drivers/planted.inc)
kw_add_host_test(drivers_wdt_control ${stub} EXPECT FAIL)
kw_planted_defect(host_drivers_wdt_control_c01 drivers/watchdog/xwdt.c "kw_drv_spin_lock(&d->lock)" "((void)d, 0u)"
  "kw_drv_spin_unlock(&d->lock, key)" "(void)key")
