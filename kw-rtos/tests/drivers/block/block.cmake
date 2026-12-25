# Class block and driver ramdev, on the real kernel. The driver tblk comes at run time, as from a module.
set(args SOURCES test_block.c tblk.c ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc
  DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/block.overlay.dts DT_MODULES tblk
  CONFIG KW_CFG_RAMDISK_BYTES=16384 KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_block VARIANTS c01 c04 c04-swlock ${args})

# Negative control: a bounds check whose sum wraps around. The test has to find it by its results; the defect leaves the
# memory of the device alone, so that the program ends by itself.
set(driver ${KW_ROOT}/drivers/block/ramdev.c)
set(good "return buf == NULL || !KW_GUARD_CHECK(RAMDEV_L2, kw_span_ok(block, count, BLOCKS)) ? KW_EINVAL : KW_OK;")
file(READ ${driver} text)
string(REPLACE "${good}" "return buf == NULL || block + count > BLOCKS ? KW_EINVAL : block < BLOCKS && count <= BLOCKS ? KW_OK : KW_ENOTSUP;" defect "${text}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT ramdev_defect.c CONTENT "${defect}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
kw_add_host_test(drivers_block_control VARIANTS c01 ${args} EXPECT FAIL)
get_target_property(files host_drivers_block_control_c01.normal SOURCES)
list(FILTER files EXCLUDE REGEX "/drivers/block/ramdev[.]c$")
set_property(TARGET host_drivers_block_control_c01.normal PROPERTY SOURCES ${files} ${CMAKE_CURRENT_BINARY_DIR}/ramdev_defect.c)
