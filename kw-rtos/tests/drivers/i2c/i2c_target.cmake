# The target role of class i2c (drivers_i2c_target) and its sub-addresses (drivers_i2c_map), on the kernel stand-in: every case by
# itself, then random controllers.
set(models ${KW_ROOT}/tests/models)
set(world i2c_world.c ${models}/xi2c_model.c ${models}/i2c_regdev_model.c ${models}/kw_regfile.c)
set(bus DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/i2c.overlay.dts)
set(stub VARIANTS c01 COMPONENTS arch soc ${bus})
set(target ${stub} SOURCES test_i2c_target.c target_bench.c ${world} ${KW_TEST_STUB_KERNEL} CONFIG KW_CFG_I2C_TARGET=1)
set(map ${stub} SOURCES test_i2c_map.c target_bench.c ${world} ${KW_TEST_STUB_KERNEL}
        CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_MAP=1 KW_CFG_I2C_MAP_SUB_MAX=8)
kw_add_host_test(drivers_i2c_target ${target})
kw_add_host_test(drivers_i2c_map ${map})

# The examples of samples/i2c_target on the real kernel: threads that are woken, stopped and asked, handlers on another core.
kw_add_host_test(drivers_i2c_examples VARIANTS c01 c02 c04 c04-swlock COMPONENTS kernel work arch arch_kernel arch_common soc ${bus}
                 SOURCES test_i2c_examples.c ${KW_ROOT}/samples/i2c_target/examples.c ${world} ${KW_TEST_POOL}
                 CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_TARGET_SLOTS=4 KW_CFG_I2C_MAP=1 DEFINES I2C_ON_KERNEL=1)

# Protocols unlike the examples, written with the public headers only, and answers that race with STOP, time-out and unregister.
kw_add_host_test(drivers_i2c_custom VARIANTS c01 c02 c04 c04-swlock COMPONENTS kernel work arch arch_kernel arch_common soc ${bus}
                 SOURCES test_i2c_custom.c ${world} ${KW_TEST_POOL}
                 CONFIG KW_CFG_I2C_TARGET=1 KW_CFG_I2C_TARGET_SLOTS=4 KW_CFG_I2C_MAP=1 DEFINES I2C_ON_KERNEL=1)

# Negative controls: a late answer that reaches the next question, and a line that goes while its memory is still written.
kw_add_host_test(drivers_i2c_target_control ${target} EXPECT FAIL)
kw_plant_defect(any_token ${KW_ROOT}/drivers/i2c/i2c_target.c "b->t.token == token)" "token != 0u)")
kw_replace_source(host_drivers_i2c_target_control_c01 ${KW_ROOT}/drivers/i2c/i2c_target.c ${any_token})
kw_add_host_test(drivers_i2c_map_control ${map} EXPECT FAIL)
kw_plant_defect(no_cut ${KW_ROOT}/drivers/i2c/i2c_map.c "(void)kw_i2c_target_cut(bus, t)" "((void)bus, (void)t)")
kw_replace_source(host_drivers_i2c_map_control_c01 ${KW_ROOT}/drivers/i2c/i2c_map.c ${no_cut})
