# The target role of class i2c (drivers_i2c_target) and its frames (drivers_i2c_map: every case by itself, drivers_i2c_frames:
# random commands and a random controller, drivers_i2c_devices: three devices that no table could
# describe, and their frames cut at every byte), on the kernel stand-in.
# 커널 대역에서 i2c 클래스의 타깃 역할(drivers_i2c_target)과 프레임을 시험한다. drivers_i2c_map은 각 케이스를 따로,
# drivers_i2c_frames는 무작위 명령과 컨트롤러를, drivers_i2c_devices는 표로 기술할 수 없는 장치 세 개와 그 프레임을 각 바이트에서
# 끊은 경우를 시험한다.
set(models ${KW_ROOT}/tests/models)
set(world i2c_world.c ${models}/xi2c_model.c ${models}/i2c_regdev_model.c ${models}/kw_regfile.c)
set(bus DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/i2c.overlay.dts)
set(stub VARIANTS c01 COMPONENTS arch soc ${bus})
set(target ${stub} SOURCES test_i2c_target.c target_bench.c ${world} ${KW_TEST_STUB_KERNEL} CONFIG KW_CFG_I2C_TARGET=1)
set(map ${stub} SOURCES test_i2c_map.c target_bench.c ${world} ${KW_TEST_STUB_KERNEL}
        CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_MAP=1 KW_CFG_I2C_REC_MAX=64)
kw_add_host_test(drivers_i2c_target ${target})
kw_add_host_test(drivers_i2c_map ${map})
kw_add_host_test(drivers_i2c_frames ${stub} SOURCES test_i2c_frames.c target_bench.c ${world} ${KW_TEST_STUB_KERNEL}
                 CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_MAP=1)
kw_add_host_test(drivers_i2c_devices ${stub} SOURCES test_i2c_devices.c target_bench.c ${world} ${KW_TEST_STUB_KERNEL}
                 CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_MAP=1)

# The examples of samples/i2c_target on the real kernel: threads that are woken, stopped and asked, handlers on another core.
# 실제 커널에서 samples/i2c_target 예제를 실행하며 깨우거나 멈추거나 요청을 받는 스레드와 다른 코어의 핸들러를 시험한다.
kw_add_host_test(drivers_i2c_examples VARIANTS c01 c02 c04 c04-swlock COMPONENTS kernel work arch arch_kernel arch_common soc ${bus}
                 SOURCES test_i2c_examples.c ${KW_ROOT}/samples/i2c_target/examples.c ${world} ${KW_TEST_POOL}
                 CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_TARGET_SLOTS=4 KW_CFG_I2C_MAP=1 KW_CFG_I2C_REC_MAX=64 DEFINES I2C_ON_KERNEL=1)

# Protocols unlike the examples, written with the public headers only, and answers that race with STOP, time-out and unregister.
# 공개 헤더만 써서 예제와 다른 프로토콜을 구현하고 STOP, 시간 초과, 등록 해제와 경합하는 응답을 시험한다.
kw_add_host_test(drivers_i2c_custom VARIANTS c01 c02 c04 c04-swlock COMPONENTS kernel work arch arch_kernel arch_common soc ${bus}
                 SOURCES test_i2c_custom.c ${world} ${KW_TEST_POOL}
                 CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_TARGET_SLOTS=4 KW_CFG_I2C_MAP=1 DEFINES I2C_ON_KERNEL=1)

# Negative controls: a late answer that reaches the next question, and a unit that goes while its memory is still written.
# 음성 대조군은 늦은 응답이 다음 요청에 전달되는 경우와 아직 메모리에 쓰는 중인 유닛이 사라지는 경우다.
kw_add_host_test(drivers_i2c_target_control ${target} EXPECT FAIL)
kw_plant_defect(any_token ${KW_ROOT}/drivers/i2c/i2c_target.c "b->t.token == token)" "token != 0u)")
kw_replace_source(host_drivers_i2c_target_control_c01 ${KW_ROOT}/drivers/i2c/i2c_target.c ${any_token})
kw_add_host_test(drivers_i2c_map_control ${map} EXPECT FAIL)
kw_plant_defect(still_there ${KW_ROOT}/drivers/i2c/i2c_map.c "b->t.buf = &p->f.byte;" "(void)0;")
kw_replace_source(host_drivers_i2c_map_control_c01 ${KW_ROOT}/drivers/i2c/i2c_map.c ${still_there})
