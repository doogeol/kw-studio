# Class i2c: the class core, the model controller xi2c and the chip driver xpmic.
# i2c 클래스의 클래스 코어, 모델 컨트롤러 xi2c와 칩 드라이버 xpmic
set(models ${KW_ROOT}/tests/models)
set(world i2c_world.c i2c_cases.c ${models}/xi2c_model.c ${models}/i2c_regdev_model.c ${models}/kw_regfile.c)
set(dts ${CMAKE_CURRENT_SOURCE_DIR}/i2c.overlay.dts)
set(all DTS full DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/i2c_mod.overlay.dts DT_MODULES i2cbasic
        CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_DRIVER_MODULES=1)

# Deterministic, on the kernel stand-in; "plain" without the target role and without loadable drivers.
# 커널 대역에서 매번 같은 결과를 내는 테스트다. "plain"은 타깃 역할과 로드 가능 드라이버를 뺀다.
set(stub VARIANTS c01 COMPONENTS arch soc SOURCES test_i2c.c ${world} ${KW_TEST_STUB_KERNEL})
kw_add_host_test(drivers_i2c ${stub} ${all})
kw_add_host_test(drivers_i2c_plain ${stub} DTS full DT_OVERLAYS ${dts} CONFIG KW_CFG_I2C_TARGET=0 KW_CFG_DRIVER_MODULES=0)
# On a derived chip whose controller lies elsewhere.
# 컨트롤러 위치가 다른 파생 칩에서 시험한다.
kw_add_host_test(drivers_i2c_moved ${stub} DTS full CONFIG KW_CFG_I2C_TARGET=0 KW_CFG_DRIVER_MODULES=0
                 DT_OVERLAYS ${dts} ${KW_ROOT}/tests/drivers/derived/moved_i2c.overlay.dts)

# On the real kernel: threads that block, handlers on another core. xi2c_late.c is the driver with a place where the test can
# hold its handler.
# 실제 커널에서 블록되는 스레드와 다른 코어의 핸들러를 시험한다. xi2c_late.c에는 테스트가 핸들러를 멈춰 둘 수 있는 지점이 있다.
kw_add_host_test(drivers_i2c_kernel VARIANTS c01 c04 c04-swlock SOURCES test_i2c_kernel.c ${world} ${KW_TEST_POOL}
                 COMPONENTS kernel work arch arch_kernel arch_common soc ${all} DEFINES I2C_ON_KERNEL=1)
foreach(variant c01 c04 c04_swlock)
  kw_replace_source(host_drivers_i2c_kernel_${variant} ${KW_ROOT}/drivers/i2c/xi2c.c ${CMAKE_CURRENT_SOURCE_DIR}/xi2c_late.c)
endforeach()

# Negative controls: the deterministic suite with one defect in the driver and with one in the class core. kw_plant_defect()
# and kw_replace_source() come from tests/drivers/core, which is configured before this directory.
# 음성 대조군은 드라이버 또는 클래스 코어에 결함을 하나씩 넣어 같은 조건으로 반복할 수 있는 테스트 모음을 실행한다.
# kw_plant_defect()와 kw_replace_source()는 이 디렉터리보다 먼저 구성하는 tests/drivers/core에서 가져온다.
kw_add_host_test(drivers_i2c_abort_control ${stub} ${all} EXPECT FAIL)
kw_plant_defect(no_abort ${KW_ROOT}/drivers/i2c/xi2c.c "    kw_reg_write32(base + XI2C_CMD, XI2C_CMD_ABORT)" "    (void)0")
kw_replace_source(host_drivers_i2c_abort_control_c01 ${KW_ROOT}/drivers/i2c/xi2c.c ${no_abort})
kw_add_host_test(drivers_i2c_limit_control ${stub} ${all} EXPECT FAIL)
kw_plant_defect(no_limit ${KW_ROOT}/drivers/i2c/i2c_core.c "num > b->max_msgs" "0")
kw_replace_source(host_drivers_i2c_limit_control_c01 ${KW_ROOT}/drivers/i2c/i2c_core.c ${no_limit})
