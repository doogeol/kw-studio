# Class spmi: the class core and the model controller xspmi.
set(models ${KW_ROOT}/tests/models)
set(world spmi_world.c spmi_cases.c ${models}/xspmi_model.c ${models}/spmi_bus_model.c ${models}/kw_regfile.c)
set(dts ${CMAKE_CURRENT_SOURCE_DIR}/spmi.overlay.dts)
set(driver ${KW_ROOT}/drivers/spmi/xspmi.c)          # what a module would bring
set(loadable DTS full DT_OVERLAYS ${dts} DT_MODULES xspmi CONFIG KW_CFG_DRIVER_MODULES=1)

# Deterministic, on the kernel stand-in: the driver in the firmware, with devices on the bus; the driver loaded at run time.
set(stub VARIANTS c01 COMPONENTS arch soc)
kw_add_host_test(drivers_spmi ${stub} SOURCES test_spmi.c ${world} ${KW_TEST_STUB_KERNEL} DTS full
                 DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/spmi_dev.overlay.dts CONFIG KW_CFG_DRIVER_MODULES=0)
kw_add_host_test(drivers_spmi_loadable ${stub} SOURCES test_spmi.c ${world} ${driver} ${KW_TEST_STUB_KERNEL} ${loadable}
                 DEFINES SPMI_LOADABLE=1)

# On the real kernel: threads that block, handlers on another core. xspmi_late.c is the driver with a place where the test can
# hold its handler.
kw_add_host_test(drivers_spmi_kernel VARIANTS c01 c04 c04-swlock SOURCES test_spmi_kernel.c ${world} xspmi_late.c ${KW_TEST_POOL}
                 COMPONENTS kernel work arch arch_kernel arch_common soc ${loadable} DEFINES SPMI_ON_KERNEL=1)

# Negative controls: the deterministic suite with one defect in the driver and with one in the class core. kw_plant_defect()
# and kw_replace_source() come from tests/drivers/core, which is configured before this directory.
set(control ${stub} SOURCES test_spmi.c ${world} ${KW_TEST_STUB_KERNEL} DTS full EXPECT FAIL CONFIG KW_CFG_DRIVER_MODULES=0
            DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/spmi_dev.overlay.dts)
kw_add_host_test(drivers_spmi_parity_control ${control})
kw_plant_defect(no_parity ${driver} "if (st & XSPMI_ST_RDERR)" "if (0)")
kw_replace_source(host_drivers_spmi_parity_control_c01 ${driver} ${no_parity})
kw_add_host_test(drivers_spmi_burst_control ${control})
kw_plant_defect(burst ${KW_ROOT}/drivers/spmi/spmi_core.c "if (addr <= 0xFFu && n > 0x100u - addr)" "if (0)")
kw_replace_source(host_drivers_spmi_burst_control_c01 ${KW_ROOT}/drivers/spmi/spmi_core.c ${burst})
