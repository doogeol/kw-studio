# Needs the component littlefs (cmake/littlefs.cmake) in the same set.
kw_component(fs
  SOURCES    kw_fs.c ${KW_ROOT}/drivers/block/ramdisk.c
  SOURCES_IF KW_CFG_SHELL kw_fs_shell.c
  ENABLE     KW_CFG_FS)
