# Two drivers of one class: a base board with one port, and a derived board that adds a port with another driver. The test
# and the drivers do not differ.
set(args VARIANTS c01 SOURCES test_drv_derived.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc DTS full)
set(dts ${CMAKE_CURRENT_SOURCE_DIR}/base.overlay.dts)
kw_add_host_test(drivers_derived_base ${args} DT_OVERLAYS ${dts})
kw_add_host_test(drivers_derived ${args} DT_OVERLAYS ${dts} ${CMAKE_CURRENT_SOURCE_DIR}/derived.overlay.dts)
# The image of the base board has nothing of the second driver.
get_target_property(files host_drivers_derived_base_c01.normal SOURCES)
if(files MATCHES "ptfar" OR NOT files MATCHES "ptnear")
  message(FATAL_ERROR "drivers_derived_base: its sources are not those of its devicetree: ${files}")
endif()
