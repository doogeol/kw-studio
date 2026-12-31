# kw_chain(): from the name of a board to its SoC, include path and sources, bases included.
# kw_chain()은 보드 이름에서 기반 항목까지 포함한 SoC, 포함 경로와 소스 목록을 구한다.
#
#   kw_chain(<out> <board> [<soc>])         <soc> replaces the SoC that the board names: for tests only
# kw_chain(<out> <board> [<soc>])의 <soc>는 테스트 전용이며 보드가 지정한 SoC를 대체한다
#
# A board is a directory below boards/ with a board.cmake, a SoC one below soc/ with a soc.cmake. These files may set:
#   board.cmake   KW_BOARD_BASE     the board this one is derived from; absent = none
#                 KW_SOC            directory below soc/
#                 KW_BOARD_SOURCES  C files of this directory
#                 KW_BOARD_MAIN     optional file defining rom_main(), nearest board wins
#   soc.cmake     KW_SOC_BASE       the SoC this one is derived from; absent = none
#                 KW_ARCH           arm or riscv: directory below arch/
#                 KW_CPU            -mcpu (arm) or -march (riscv) of the compiler
#                 KW_SOC_SOURCES    C files of this directory
# Everything a derivative does not have itself comes from its base:
#   - its directory stands before the base's on the include path, so <soc.dtsi>, <board.dts>, <kw_soc.h>, <kw_soc_asm.inc> and
#     <kw_board.h> are the derivative's for every file that names them, and a file that it lacks is found in the base;
#   - what its .cmake file does not set keeps the value of the base;
#   - the sources of every level are compiled; the linker drops the functions that no hook names any more.
# 보드는 boards/ 아래에 board.cmake가 있는 디렉터리이고 SoC는 soc/ 아래에 soc.cmake가 있는 디렉터리다. board.cmake의
# KW_BOARD_BASE는 기반 보드(생략하면 없음), KW_SOC는 soc/ 아래 디렉터리, KW_BOARD_SOURCES는 현재 디렉터리의 C 파일이다.
# soc.cmake의 KW_SOC_BASE는 기반 SoC(생략하면 없음), KW_ARCH는 arch/ 아래 arm 또는 riscv 디렉터리, KW_CPU는 컴파일러의 -mcpu(arm)
# 또는 -march(riscv), KW_SOC_SOURCES는 현재 디렉터리의 C 파일이다. 파생 대상에 없는 것은 모두 기반 대상에서 가져온다. 포함
# 경로에서는 파생 디렉터리가 먼저라서 어느 파일에서든 <soc.dtsi>, <board.dts>, <kw_soc.h>, <kw_soc_asm.inc>, <kw_board.h>는 파생
# 쪽 파일을 우선하고 없으면 기반 쪽에서 찾는다. .cmake가 설정하지 않은 값은 기반 쪽 값을 유지한다. 모든 단계의 소스를 컴파일하고
# 더 이상 어떤 훅도 참조하지 않는 함수는 링커가 제거한다.
#
# Sets in the scope of the caller:
#   <out>_SOC, <out>_ARCH, <out>_CPU
#   <out>_SOC_LEVELS, <out>_BOARD_LEVELS    names, the chosen one first, then its base, and so on
#   <out>_INCLUDES  include path without the directory of the generated files, which stands before it
#   <out>_SOURCES   C files of SoC, then board, the base before what is derived from it
#   <out>_FILES     every .cmake file that was read
# 호출자 범위에 <out>_SOC, <out>_ARCH, <out>_CPU 등을 설정한다. <out>_SOC_LEVELS와 <out>_BOARD_LEVELS의 이름은 선택한 항목부터
# 기반 쪽으로 나열한다. <out>_INCLUDES는 맨 앞에 올 생성 파일 디렉터리를 제외한 포함 경로다. <out>_SOURCES는 SoC와 보드 순으로 각
# 기반 대상부터 파생 대상까지의 C 파일이다. <out>_FILES는 읽은 모든 .cmake 파일이다.
#
# Used by the toolchain files too, so it must not need a project() or a compiler.
# 툴체인 파일에서도 사용하므로 project()나 컴파일러가 필요하면 안 된다.

include_guard()
get_filename_component(KW_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# Reads <kind>.cmake of <name> and of its bases. Sets LEVELS, SOURCES, FILES and, for each further argument, the value of the
# level nearest to <name>.
# <name>과 그 기반 항목들의 <kind>.cmake를 읽는다. LEVELS, SOURCES, FILES를 설정하고 나머지 인자마다 <name>에 가장 가까운 단계의
# 값을 설정한다.
function(_kw_read_levels kind top name)
    string(TOUPPER "KW_${kind}" prefix)
    set(allowed ${ARGN} ${prefix}_BASE ${prefix}_SOURCES)
    foreach(v IN LISTS ARGN)
        set(nearest_${v} "")
    endforeach()
    set(levels "")
    set(sources "")
    set(files "")
    while(NOT name STREQUAL "")
        set(dir "${KW_ROOT}/${top}/${name}")
        if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR NOT EXISTS "${dir}/${kind}.cmake")
            message(FATAL_ERROR "kw-rom: no ${kind} \"${name}\": ${top}/${name}/${kind}.cmake does not exist")
        endif()
        if(name IN_LIST levels)
            message(FATAL_ERROR "kw-rom: the ${kind} \"${name}\" is derived from itself")
        endif()
        list(APPEND levels "${name}")
        list(LENGTH levels n)
        if(n GREATER 3)
            message(FATAL_ERROR "kw-rom: more than three levels of derivation at the ${kind} \"${name}\"")
        endif()

        # A name that nobody reads would be a setting without effect.
        # 아무도 읽지 않는 이름은 효과가 없는 설정이 된다.
        file(READ "${dir}/${kind}.cmake" text)
        string(REGEX REPLACE "#[^\n]*" "" text "${text}")
        string(REGEX MATCHALL "[Ss][Ee][Tt][ \t\r\n]*\\([ \t\r\n]*KW_[A-Za-z0-9_]*" settings "${text}")
        foreach(setting IN LISTS settings)
            string(REGEX REPLACE "^.*\\([ \t\r\n]*" "" v "${setting}")
            if(NOT v IN_LIST allowed)
                message(FATAL_ERROR "kw-rom: ${top}/${name}/${kind}.cmake sets ${v}: unknown, allowed are ${allowed}")
            endif()
        endforeach()

        foreach(v IN LISTS allowed)
            set(${v} "")
        endforeach()
        include("${dir}/${kind}.cmake")
        # Keep the entry separate from accumulated sources. A derivative can replace it.
        # 진입점은 누적되는 소스 목록과 분리해 파생 보드에서 교체할 수 있다.
        if(kind STREQUAL "board" AND NOT KW_BOARD_MAIN STREQUAL "")
            if(NOT KW_BOARD_MAIN MATCHES "^[A-Za-z0-9_]+[.]c$" OR NOT EXISTS "${dir}/${KW_BOARD_MAIN}"
               OR IS_DIRECTORY "${dir}/${KW_BOARD_MAIN}" OR KW_BOARD_MAIN IN_LIST KW_BOARD_SOURCES)
                message(FATAL_ERROR "kw-rom: ${top}/${name}: KW_BOARD_MAIN must name one local C file outside KW_BOARD_SOURCES: ${KW_BOARD_MAIN}")
            endif()
            set(KW_BOARD_MAIN "${dir}/${KW_BOARD_MAIN}")
        endif()
        foreach(v IN LISTS ARGN)
            if(nearest_${v} STREQUAL "")
                set(nearest_${v} "${${v}}")
            endif()
        endforeach()
        set(own "${${prefix}_SOURCES}")
        list(TRANSFORM own PREPEND "${dir}/")
        set(sources ${own} ${sources})
        list(APPEND files "${dir}/${kind}.cmake")
        set(name "${${prefix}_BASE}")
    endwhile()
    set(LEVELS ${levels} PARENT_SCOPE)
    set(SOURCES ${sources} PARENT_SCOPE)
    set(FILES ${files} PARENT_SCOPE)
    foreach(v IN LISTS ARGN)
        set(${v} "${nearest_${v}}" PARENT_SCOPE)
    endforeach()
endfunction()

function(kw_chain out board)
    _kw_read_levels(board boards "${board}" KW_SOC KW_BOARD_MAIN)
    set(board_levels ${LEVELS})
    set(board_sources ${SOURCES})
    set(files ${FILES})
    if(ARGC GREATER 2)
        set(KW_SOC "${ARGV2}")
    endif()
    if(KW_SOC STREQUAL "")
        message(FATAL_ERROR "kw-rom: board \"${board}\": KW_SOC is not set")
    endif()
    set(soc "${KW_SOC}")
    _kw_read_levels(soc soc "${soc}" KW_ARCH KW_CPU)
    if(NOT KW_ARCH MATCHES "^(arm|riscv)$")
        message(FATAL_ERROR "kw-rom: SoC \"${soc}\": KW_ARCH must be arm or riscv, not \"${KW_ARCH}\"")
    endif()
    if(KW_CPU STREQUAL "")
        message(FATAL_ERROR "kw-rom: SoC \"${soc}\": KW_CPU is not set")
    endif()

    set(includes ${LEVELS})
    list(TRANSFORM includes PREPEND "${KW_ROOT}/soc/")
    list(APPEND includes "${KW_ROOT}/soc")
    foreach(level IN LISTS board_levels)
        list(APPEND includes "${KW_ROOT}/boards/${level}")
    endforeach()
    list(APPEND includes "${KW_ROOT}/boards" "${KW_ROOT}/arch/${KW_ARCH}/include" "${KW_ROOT}/include")

    set(${out}_SOC "${soc}" PARENT_SCOPE)
    set(${out}_ARCH "${KW_ARCH}" PARENT_SCOPE)
    set(${out}_CPU "${KW_CPU}" PARENT_SCOPE)
    set(${out}_SOC_LEVELS ${LEVELS} PARENT_SCOPE)
    set(${out}_BOARD_LEVELS ${board_levels} PARENT_SCOPE)
    set(${out}_INCLUDES ${includes} PARENT_SCOPE)
    set(${out}_BOARD_MAIN "${KW_BOARD_MAIN}" PARENT_SCOPE)
    set(${out}_SOURCES ${SOURCES} ${board_sources} ${KW_BOARD_MAIN} PARENT_SCOPE)
    set(${out}_FILES ${files} ${FILES} PARENT_SCOPE)
endfunction()
