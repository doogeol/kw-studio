# Needs the component littlefs (cmake/littlefs.cmake) in the same set.
# 같은 구성에 littlefs 구성 요소(cmake/littlefs.cmake)가 필요하다.
kw_component(fs
  SOURCES    kw_fs.c ${KW_ROOT}/drivers/block/ramdisk.c ${KW_ROOT}/drivers/flash/spinor_cb.c
  SOURCES_IF KW_CFG_SHELL kw_fs_shell.c
  ENABLE     KW_CFG_FS)
