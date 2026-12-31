# Boards and chips (SoCs) form chains: a derived one is a directory that names its base and holds only what differs.
# 보드와 칩(SoC)은 상속 관계를 이룬다. 파생 디렉터리에는 기반 항목의 이름과 달라진 내용만 둔다.
#
#   kw_chain(<out> <board> [<soc>])
# kw_chain(<out> <board> [<soc>]) 호출 형식
#
# resolves the chain of a board, then that of the SoC the board names (or of the SoC given as third argument), and sets in the
# caller's scope
#   <out>_BOARD, <out>_SOC    the names
#   <out>_ARCH, <out>_CPU     from the soc.cmake files; a derived value replaces that of the base
#   <out>_INCLUDES            include path for the compiler and for the devicetree: the SoC levels, soc/, the board levels,
#                             boards/, derived before base, then the headers of the architecture and of the project. So
#                             <soc.dtsi>, <kw_soc.h>, <kw_board.h> find the most derived file, also from a file of the base
#   <out>_SOURCES             C sources of every SoC level, then of every board level, base first (the linker drops a function
#                             whose hook was re-pointed), then the selected main file, if any
#   <out>_BOARD_MAIN          nearest board's optional file defining bl1_main(), also sets KW_BOARD_HAS_MAIN=1 in _CONFIG
#   <out>_CONFIG              software options NAME=VALUE, one per name: the level nearest to the board wins
#   <out>_FILES               every soc.cmake and board.cmake that was read
# It needs no compiler, so the toolchain file uses it too.
# 먼저 보드의 상속 관계를 찾고 이어서 보드가 지정한 SoC(또는 세 번째 인수로 받은 SoC)의 상속 관계를 찾는다. 호출자 범위에 다음
# 값을 설정한다. <out>_BOARD와 <out>_SOC는 이름이다. <out>_ARCH와 <out>_CPU는 soc.cmake에서 가져오며 파생 항목의 값이 기반 값을
# 대체한다. <out>_INCLUDES는 컴파일러와 devicetree의 include 경로다. SoC 각 단계, soc/, 보드 각 단계, boards/ 순으로 파생 항목을
# 기반 항목보다 앞에 두고 이어서 아키텍처와 프로젝트 헤더를 둔다. 따라서 기반 파일에서도 <soc.dtsi>, <kw_soc.h>, <kw_board.h>로
# 가장 구체적인 파생 파일을 찾는다. <out>_SOURCES는 각 SoC 단계와 각 보드 단계의 C 소스를 기반부터 나열한다. 훅이 다른 함수로
# 바뀌면 링커가 이전 함수를 제거한다. <out>_BOARD_MAIN은 가장 가까운 보드가 지정한 bl1_main() 파일이다. 지정하면 _SOURCES
# 끝에 추가하고 _CONFIG에 KW_BOARD_HAS_MAIN=1을 설정한다. <out>_CONFIG는 이름별로 하나씩 둔 NAME=VALUE 옵션이며 가까운 단계가
# 우선한다. <out>_FILES는 읽은 모든 soc.cmake와 board.cmake다. 컴파일러가 필요 없어 툴체인 파일도 이 함수를 쓴다.
#
# soc/<name>/soc.cmake sets KW_SOC_BASE (derived SoCs only), KW_ARCH, KW_CPU, KW_SOC_SOURCES. boards/<name>/board.cmake sets
# KW_BOARD_BASE (derived boards only), KW_SOC, KW_BOARD_SOURCES, KW_BOARD_MAIN, KW_BOARD_CONFIG (KW_CFG_* options, see
# include/kw/kw_config.h). They set nothing else. A directory has one base, a chain at most three levels. An unknown name, a
# cycle, an unknown KW_* variable or an option that kw_config.h does not define stops the configuration.
# soc/<name>/soc.cmake는 KW_SOC_BASE(파생 SoC만), KW_ARCH, KW_CPU, KW_SOC_SOURCES를 설정한다. boards/<name>/board.cmake는
# KW_BOARD_BASE(파생 보드만), KW_SOC, KW_BOARD_SOURCES, KW_BOARD_MAIN, KW_BOARD_CONFIG(KW_CFG_* 옵션, include/kw/kw_config.h 참조)를
# 설정한다. 다른 값은 설정하지 않는다. 디렉터리당 기반은 하나이며 상속은 최대 세 단계다. 모르는 이름, 순환, 모르는 KW_* 변수,
# kw_config.h에 정의되지 않은 옵션이 있으면 구성을 중단한다.

if(NOT DEFINED KW_CHAIN_ROOT)
  get_filename_component(KW_CHAIN_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)     # where soc/ and boards/ are
      # soc/와 boards/가 있는 위치
endif()

# _kw_read(<file> <variable>...): includes a soc.cmake or board.cmake and sets the variables it may set in the caller's scope,
# "" for those it leaves alone.
# _kw_read(<file> <variable>...)는 soc.cmake 또는 board.cmake를 포함하고 허용된 변수를 호출자 범위에 설정한다. 설정하지 않은
# 변수는 ""이다.
function(_kw_read file)
  foreach(v IN LISTS ARGN)
    set(${v} "")
  endforeach()
  get_cmake_property(before VARIABLES)
  foreach(v IN LISTS before)
    if(v MATCHES "^KW_" AND NOT v IN_LIST ARGN)
      set(_was_${v} "${${v}}")
    endif()
  endforeach()
  include("${file}")
  get_cmake_property(after VARIABLES)
  foreach(v IN LISTS after)
    if(v MATCHES "^KW_" AND NOT v IN_LIST ARGN AND (NOT v IN_LIST before OR NOT "${_was_${v}}" STREQUAL "${${v}}"))
      message(FATAL_ERROR "${file} sets ${v}: it may set only ${ARGN}")
    endif()
  endforeach()
  foreach(v IN LISTS ARGN)
    set(${v} "${${v}}" PARENT_SCOPE)
  endforeach()
endfunction()

# _kw_levels(<out> soc|board <name>): the levels, derived first.
# _kw_levels(<out> soc|board <name>)는 파생 항목부터 각 단계를 반환한다.
function(_kw_levels out kind name)
  string(TOUPPER ${kind} KIND)
  set(folder ${kind})
  if(kind STREQUAL "board")
    set(folder boards)
  endif()
  set(levels "")
  while(NOT name STREQUAL "")
    if(NOT name MATCHES "^[a-z0-9_]+$" OR NOT EXISTS "${KW_CHAIN_ROOT}/${folder}/${name}/${kind}.cmake")
      message(FATAL_ERROR "unknown ${kind} \"${name}\": there is no ${folder}/${name}/${kind}.cmake")
    endif()
    if(name IN_LIST levels)
      message(FATAL_ERROR "${kind} \"${name}\" is derived from itself: ${levels} ${name}")
    endif()
    list(APPEND levels ${name})
    list(LENGTH levels n)
    if(n GREATER 3)
      message(FATAL_ERROR "the chain of a ${kind} has at most three levels: ${levels}")
    endif()
    _kw_read("${KW_CHAIN_ROOT}/${folder}/${name}/${kind}.cmake" ${_kw_${kind}_variables})
    set(name "${KW_${KIND}_BASE}")
  endwhile()
  set(${out} "${levels}" PARENT_SCOPE)
endfunction()
set(_kw_soc_variables KW_SOC_BASE KW_ARCH KW_CPU KW_SOC_SOURCES)
set(_kw_board_variables KW_BOARD_BASE KW_SOC KW_BOARD_SOURCES KW_BOARD_MAIN KW_BOARD_CONFIG)

function(kw_chain out board)
  set(soc "${ARGN}")
  set(config "")
  set(names "")
  set(board_sources "")
  set(board_main "")
  set(soc_sources "")
  set(files "")
  set(options_file "include/kw/kw_config.h")
  set(known "")
  if(EXISTS "${KW_CHAIN_ROOT}/${options_file}")
    file(STRINGS "${KW_CHAIN_ROOT}/${options_file}" known REGEX "^#define KW_CFG_")
    list(TRANSFORM known REPLACE "^#define (KW_CFG_[A-Z0-9_]+).*$" "\\1")
  endif()
  _kw_levels(boards board "${board}")
  if(NOT boards)
    message(FATAL_ERROR "no board is named: set KW_BOARD to a directory of boards/")
  endif()
  foreach(level IN LISTS boards)
    set(file "${KW_CHAIN_ROOT}/boards/${level}/board.cmake")
    list(APPEND files "${file}")
    _kw_read("${file}" ${_kw_board_variables})
    if("${soc}" STREQUAL "")
      set(soc "${KW_SOC}")
    endif()
    # Visit derived boards first. Only the nearest main is linked, even if its base also provides one.
    # 파생 보드부터 검사해 기반 보드도 진입점을 제공할 때 가장 가까운 파일 하나만 링크한다.
    if(NOT "${KW_BOARD_MAIN}" STREQUAL "")
      set(entry "${KW_CHAIN_ROOT}/boards/${level}/${KW_BOARD_MAIN}")
      if(NOT KW_BOARD_MAIN MATCHES "^[A-Za-z0-9_]+[.]c$" OR NOT EXISTS "${entry}"
         OR IS_DIRECTORY "${entry}" OR KW_BOARD_MAIN IN_LIST KW_BOARD_SOURCES)
        message(FATAL_ERROR "${file}: KW_BOARD_MAIN must name one local C file outside KW_BOARD_SOURCES: ${KW_BOARD_MAIN}")
      endif()
      if(board_main STREQUAL "")
        set(board_main "${entry}")
        list(APPEND config KW_BOARD_HAS_MAIN=1)
      endif()
    endif()
    set(here "")
    foreach(option IN LISTS KW_BOARD_CONFIG)
      if(NOT option MATCHES "^(KW_CFG_[A-Z0-9_]+)=[0-9A-Za-z_]+$")
        message(FATAL_ERROR "${file}: KW_BOARD_CONFIG has \"${option}\", not KW_CFG_<NAME>=<VALUE>")
      endif()
      set(name ${CMAKE_MATCH_1})
      if(name IN_LIST here)
        message(FATAL_ERROR "${file} sets ${name} twice")
      endif()
      if(NOT name IN_LIST known)                # nothing would read it, and the default would stay without a word
                                                # 아무도 읽지 않아 알림 없이 기본값이 그대로 남게 된다.
        message(FATAL_ERROR "${file} sets ${name}: ${options_file} has no such option")
      endif()
      list(APPEND here ${name})
      if(NOT name IN_LIST names)
        list(APPEND names ${name})
        list(APPEND config "${option}")
      endif()
    endforeach()
    list(TRANSFORM KW_BOARD_SOURCES PREPEND "${KW_CHAIN_ROOT}/boards/${level}/")
    set(board_sources ${KW_BOARD_SOURCES} ${board_sources})
  endforeach()
  if("${soc}" STREQUAL "")
    message(FATAL_ERROR "board \"${board}\": no board.cmake of its chain sets KW_SOC")
  endif()
  _kw_levels(socs soc "${soc}")
  set(arch "")
  set(cpu "")
  foreach(level IN LISTS socs)
    set(file "${KW_CHAIN_ROOT}/soc/${level}/soc.cmake")
    list(APPEND files "${file}")
    _kw_read("${file}" ${_kw_soc_variables})
    foreach(v arch cpu)
      string(TOUPPER ${v} V)
      if("${${v}}" STREQUAL "")
        set(${v} "${KW_${V}}")
      endif()
    endforeach()
    list(TRANSFORM KW_SOC_SOURCES PREPEND "${KW_CHAIN_ROOT}/soc/${level}/")
    set(soc_sources ${KW_SOC_SOURCES} ${soc_sources})
  endforeach()
  foreach(v arch cpu)
    if("${${v}}" STREQUAL "")
      string(TOUPPER ${v} V)
      message(FATAL_ERROR "soc \"${soc}\": no soc.cmake of its chain sets KW_${V}")
    endif()
  endforeach()
  list(TRANSFORM socs PREPEND "${KW_CHAIN_ROOT}/soc/")
  list(TRANSFORM boards PREPEND "${KW_CHAIN_ROOT}/boards/")
  set(${out}_BOARD "${board}" PARENT_SCOPE)
  set(${out}_SOC "${soc}" PARENT_SCOPE)
  set(${out}_ARCH "${arch}" PARENT_SCOPE)
  set(${out}_CPU "${cpu}" PARENT_SCOPE)
  set(${out}_INCLUDES ${socs} "${KW_CHAIN_ROOT}/soc" ${boards} "${KW_CHAIN_ROOT}/boards"
    "${KW_CHAIN_ROOT}/arch/${arch}/include" "${KW_CHAIN_ROOT}/include" PARENT_SCOPE)
  set(${out}_BOARD_MAIN "${board_main}" PARENT_SCOPE)
  set(${out}_SOURCES ${soc_sources} ${board_sources} ${board_main} PARENT_SCOPE)
  set(${out}_CONFIG "${config}" PARENT_SCOPE)
  set(${out}_FILES "${files}" PARENT_SCOPE)
endfunction()
