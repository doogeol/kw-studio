# The driver core and a synthetic driver on the simulated bus, with a stand-in for the kernel: one host thread, virtual
# time. The overlay describes the devices; test_drv_core.c holds the small drivers and arrives through their bindings.
set(models ${KW_ROOT}/tests/models)
set(args VARIANTS c01
  SOURCES     ${KW_TEST_STUB_KERNEL} ${models}/regtest_model.c ${models}/busmaster_model.c ${models}/kw_regfile.c
  COMPONENTS  arch soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/drvtest.overlay.dts
  DT_MODULES  rtmod rtbad rtline
  CONFIG      KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(drivers_core ${args})
kw_add_host_test(drivers_core_line32 ${args} KW_CFG_DMA_CACHE_LINE=32)      # the alignment rule of a data cache

# A board without devices, with and without loadable drivers.
set(empty VARIANTS c01 SOURCES test_empty.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS none)
kw_add_host_test(drivers_empty ${empty} CONFIG KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_empty_builtin ${empty} CONFIG KW_CFG_DRIVER_MODULES=0)

# The driver core used by several host threads at once. The test brings the kernel calls itself.
set(core ${KW_ROOT}/drivers/core/kw_device.c)
set(race VARIANTS c02
  SOURCES     test_drv_race.c ${models}/regtest_model.c ${models}/kw_regfile.c
  COMPONENTS  arch soc
  DTS         full
  DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/drvtest.overlay.dts ${CMAKE_CURRENT_SOURCE_DIR}/race.overlay.dts
  DT_MODULES  rtmod rtbad rtline)
kw_add_host_test(drivers_race ${race})
# Its negative control: the loser of core_enter() stores the flag, too. The store can overtake the holder's, which clears
# the flag without the lock, and the core stays busy for ever. The object set gets a changed copy of kw_device.c.
kw_add_host_test(drivers_race_control ${race} EXPECT FAIL)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${core})
file(READ ${core} text)
string(REPLACE "    if (!busy)  " "    if (1)      " defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "drivers_race_control: no line \"if (!busy)\" in ${core}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT kw_device_defect.c CONTENT "${defect}" @ONLY)
get_target_property(files host_drivers_race_control_c02.normal SOURCES)
list(TRANSFORM files REPLACE "^${core}$" "${CMAKE_CURRENT_BINARY_DIR}/kw_device_defect.c")
set_property(TARGET host_drivers_race_control_c02.normal PROPERTY SOURCES ${files})
target_include_directories(host_drivers_race_control_c02.normal PRIVATE ${KW_ROOT}/drivers/core)
