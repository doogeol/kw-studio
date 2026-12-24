# littlefs v2.11.3 (third_party/littlefs, unmodified). Its options are in include/kw/kw_config.h: every
# translation unit of a set gets them from the forced kw_autoconf.h, lfs.c included.
kw_component(littlefs
  SOURCES  ${KW_ROOT}/third_party/littlefs/lfs.c ${KW_ROOT}/third_party/littlefs/lfs_util.c
  INCLUDES ${KW_ROOT}/third_party/littlefs
  ENABLE   KW_CFG_FS
  KINDS    firmware host
  THIRD_PARTY)
