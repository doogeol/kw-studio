# Compile-only sets: configurations that broke the build before. Part of all, never linked. DTS none: the
# rule "not more cores than cpu nodes" is about images. Every set pins its own backend: the one of the board may
# be right for its number of cores only.
set(portable kernel work fw fs littlefs module shell libc)
set(up ${KW_PINS_ONE_CORE})
if(KW_ARCH STREQUAL "sim")
  # -Warray-bounds of the host clang; the other breakers show with ARM GCC only.
  kw_add_objects(chk_hist1 KIND host COMPONENTS ${portable} PIN ${up} KW_CFG_SHELL_HISTORY=1 KW_CFG_SHELL_LINE=64)
else()
  kw_add_objects(chk_max KIND firmware DTS none COMPONENTS ${portable}
    PIN KW_CFG_NUM_CORES=32 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK KW_CFG_PRIO_LEVELS=32 KW_CFG_LOCK_STATS=1)
  kw_add_objects(chk_o2_up KIND firmware DTS none COMPONENTS ${portable} OPTIMIZE -O2 PIN ${up})
  kw_add_objects(chk_min KIND firmware DTS none COMPONENTS ${portable}
    PIN ${up} KW_CFG_PRIO_LEVELS=4 KW_CFG_SHELL_HISTORY=0 KW_CFG_SHELL_THREADS=1 KW_CFG_FW_MAX_ACTORS=1
        KW_CFG_FW_MAX_SIG=1 KW_CFG_FW_MAX_POOLS=1)
  kw_add_objects(chk_hist1 KIND firmware DTS none COMPONENTS ${portable} PIN ${up} KW_CFG_SHELL_HISTORY=1)
endif()
