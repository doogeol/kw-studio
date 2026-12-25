kw_add_host_test(fs SOURCES test_fs.c ${KW_ROOT}/tests/models/spi_nor_model.c)

# The guards between littlefs and the block device.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
set(guard VARIANTS c01 SOURCES test_fs_guard.c COMPONENTS kernel work arch arch_kernel arch_common soc fs littlefs WITHOUT KW_CFG_SHELL)
kw_add_host_test(fs_guard ${guard})
kw_guard_controls(fs_guard LAYERS FS_L3 ALONE MEM_M1 PATH FS_L3 RAMDISK_L2 RAMDISK_L4 TEST ${guard})

# The comparison of kw_fs.c with the size in the superblock stands behind the one of littlefs, so it is tested with a littlefs
# that believes every superblock.
set(core ${KW_ROOT}/third_party/littlefs/lfs.c)
set(good "&& superblock.block_count != lfs->cfg->block_count)")
file(READ ${core} text)
string(REPLACE "${good}" "&& 0)" blind "${text}")
if(blind STREQUAL text)
  message(FATAL_ERROR "no text \"${good}\" in ${core}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT lfs_blind.c CONTENT "${blind}" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${core})
kw_add_host_test(fs_guard_believes ${guard})
kw_add_host_test(fs_guard_no_fs_l1_control ${guard} DEFINES KW_SWEEP_MUTANT=1 "KW_GUARD_MUT=KW_GUARD_BIT(FS_L1)" EXPECT FAIL)
foreach(area fs_guard_believes fs_guard_no_fs_l1_control)
  get_target_property(files host_${area}_c01.tp SOURCES)
  list(FILTER files EXCLUDE REGEX "/lfs[.]c$")
  set_property(TARGET host_${area}_c01.tp PROPERTY SOURCES ${files} ${CMAKE_CURRENT_BINARY_DIR}/lfs_blind.c)
  target_include_directories(host_${area}_c01.tp PRIVATE ${KW_ROOT}/third_party/littlefs)
endforeach()
