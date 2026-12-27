# Compile-only sets of the components mline and diag, for the CPU of this board: every option alone, with exactly what the
# rules of kw/kw_config.h demand, all of them together, and none. calls.c uses every macro of the headers. Every pair of
# options: tests/tools/test_zero_cost.py. A derived board compiles what its base compiles.
# 보드 CPU에 맞춰 mline과 diag 구성 요소를 컴파일만 한다. kw/kw_config.h 규칙에 꼭 필요한 설정만 더해 각 옵션을 하나씩 켜고, 모두
# 켜거나 모두 끈 경우도 확인한다. calls.c는 헤더의 모든 매크로를 쓴다. 옵션 두 개의 모든 조합은 tests/tools/test_zero_cost.py가
# 검사한다. 파생 보드는 원본 보드와 같은 대상을 컴파일한다.
list(LENGTH KW_BOARD_CHAIN length)
if(KW_ARCH STREQUAL "sim" OR length GREATER 1)
  return()
endif()
# Only the last set has the devicetree of the board, and with it the drivers and the console.
# 마지막 구성에만 보드 devicetree와 그에 따른 드라이버와 콘솔이 있다.
function(set_of name)
  set(dts DTS none)
  if(name STREQUAL "all")
    set(dts)
  endif()
  kw_add_objects(chk_diag_${name} ${dts} COMPONENTS libc mline diag SOURCES calls.c CONFIG ${ARGN})
endfunction()
set(info KW_CFG_IMAGE_INFO=1)
set(crash ${info} KW_CFG_CRASH_RECORD=1)
set_of(none)
set_of(info      ${info})
set_of(log       ${info} KW_CFG_LOG_LEVEL=4)
set_of(log_text  KW_CFG_LOG_LEVEL=1 KW_CFG_LOG_TEXT=1)
set_of(log_keep  ${info} KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_KEEP=1 KW_CFG_LOG_SYNC=1)
set_of(counters  KW_CFG_COUNTERS=1)
set_of(crash     ${crash})
set_of(supervise KW_CFG_SUPERVISE=1)
set_of(recovery  ${crash} KW_CFG_RECOVERY=1)
set_of(shell     ${info} KW_CFG_SHELL=1 KW_CFG_DIAG_SHELL=1 KW_CFG_BOOT=0)
set_of(xfer      KW_CFG_SHELL=1 KW_CFG_XFER=1)
set_of(all       ${crash} KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_KEEP=1 KW_CFG_COUNTERS=1 KW_CFG_SUPERVISE=1 KW_CFG_RECOVERY=1
                 KW_CFG_SHELL=1 KW_CFG_DIAG_SHELL=1 KW_CFG_XFER=1)
