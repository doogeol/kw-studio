# kw_chain(): from the name of a board to its SoC, include path and sources, bases included.
#
#   kw_chain(<out> <board> [<soc>])         <soc> replaces the SoC that the board names: for tests only
#
# A board is a directory below boards/ with a board.cmake, a SoC one below soc/ with a soc.cmake. These files may set:
#   board.cmake   KW_BOARD_BASE     the board this one is derived from; absent = none
#                 KW_SOC            directory below soc/
#                 KW_BOARD_SOURCES  C files of this directory
#   soc.cmake     KW_SOC_BASE       the SoC this one is derived from; absent = none
#                 KW_ARCH           arm or riscv: directory below arch/
#                 KW_CPU            -mcpu (arm) or -march (riscv) of the compiler
#                 KW_SOC_SOURCES    C files of this directory
# Everything a derivative does not have itself comes from its base:
#   - its directory stands before the base's on the include path, so <soc.dtsi>, <board.dts>, <kw_soc.h>, <kw_soc_asm.inc> and
#     <kw_board.h> are the derivative's for every file that names them, and a file that it lacks is found in the base;
#   - what its .cmake file does not set keeps the value of the base;
#   - the sources of every level are compiled; the linker drops the functions that no hook names any more.
#
# Sets in the scope of the caller:
#   <out>_SOC, <out>_ARCH, <out>_CPU
#   <out>_SOC_LEVELS, <out>_BOARD_LEVELS    names, the chosen one first, then its base, and so on
#   <out>_INCLUDES  include path without the directory of the generated files, which stands before it
#   <out>_SOURCES   C files of SoC, then board, the base before what is derived from it
#   <out>_FILES     every .cmake file that was read
#
# Used by the toolchain files too, so it must not need a project() or a compiler.

include_guard()
get_filename_component(KW_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# Reads <kind>.cmake of <name> and of its bases. Sets LEVELS, SOURCES, FILES and, for each further argument, the value of the
# level nearest to <name>.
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
    _kw_read_levels(board boards "${board}" KW_SOC)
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
    set(${out}_SOURCES ${SOURCES} ${board_sources} PARENT_SCOPE)
    set(${out}_FILES ${files} ${FILES} PARENT_SCOPE)
endfunction()
