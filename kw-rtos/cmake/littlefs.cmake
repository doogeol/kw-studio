# littlefs v2.11.3 (third_party/littlefs, unmodified). Its options are in include/kw/kw_config.h: every
# translation unit of a set gets them from the forced kw_autoconf.h, lfs.c included.
# 수정하지 않은 littlefs v2.11.3(third_party/littlefs)이다. 옵션은 include/kw/kw_config.h에 있다. lfs.c를 포함한 집합의 모든 번역
# 단위가 강제 포함되는 kw_autoconf.h에서 옵션을 받는다.
kw_component(littlefs
  SOURCES  ${KW_ROOT}/third_party/littlefs/lfs.c ${KW_ROOT}/third_party/littlefs/lfs_util.c
  INCLUDES ${KW_ROOT}/third_party/littlefs
  ENABLE   KW_CFG_FS
  THIRD_PARTY)
