# kw_chain(): from the name of a chip and a board to include path and source list, bases included.
#
#   kw_chain(<out> <chip> <board>)
#
# A chip is a directory below chips/, a board one below boards/. A derived chip names its base in chip.cmake
# (KW_CHIP_BASE), a derived board by the line #include "../<base>/board.h" of its board.h. Everything a derivative does
# not have itself comes from its base:
#   - its directory stands before the base's on the include path, so <chip.h> is the derivative's for every source file
#     and a file that it lacks (hooks.h, start.inc) is found in the base;
#   - what its chip.cmake does not set keeps the value of the base;
#   - hooks.c of every level is compiled; the linker drops the functions that no hook names any more.
#
# Sets in the scope of the caller:
#   <out>_ARCH      arm or riscv: directory below src/ with the start code and the linker script
#   <out>_CPU       -mcpu (arm) or -march (riscv) of the compiler
#   <out>_INCLUDES  include path: levels of the board, levels of the chip, src/
#   <out>_DEFINES   macros for every C file
#   <out>_C_SOURCES C files in link order: part of what decides the bytes of a ROM, so a fixed list and never a glob
#   <out>_START     the start code
#   <out>_HEADERS   the headers of all levels, for the dependencies of files that are only preprocessed
#
# Used by the toolchain files too, so it must not need a project() or a compiler.

include_guard()
get_filename_component(KW_ROM_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

function(_kw_check_level kind name levels)
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$" OR NOT EXISTS "${KW_ROM_ROOT}/${kind}s/${name}/${kind}.h")
        message(FATAL_ERROR "kw-rom: no ${kind} \"${name}\": ${kind}s/${name}/${kind}.h does not exist")
    endif()
    if(name IN_LIST levels)
        message(FATAL_ERROR "kw-rom: the ${kind} \"${name}\" is derived from itself")
    endif()
    list(LENGTH levels n)
    if(n GREATER 2)
        message(FATAL_ERROR "kw-rom: more than three levels of derivation below the ${kind} \"${name}\"")
    endif()
endfunction()

function(kw_chain out chip board)
    set(includes "")
    set(headers "")
    set(hooks "")

    set(levels "")
    set(name "${board}")
    while(NOT name STREQUAL "")
        _kw_check_level(board "${name}" "${levels}")
        list(APPEND levels "${name}")
        set(dir "${KW_ROM_ROOT}/boards/${name}")
        list(APPEND includes "${dir}")
        list(APPEND headers "${dir}/board.h")
        if(EXISTS "${dir}/hooks.c")
            list(APPEND hooks "${dir}/hooks.c")
        endif()
        file(STRINGS "${dir}/board.h" line REGEX "^#include \"\\.\\./[^/]+/board\\.h\"")
        set(name "")
        if(line MATCHES "\"\\.\\./([^/]+)/board\\.h\"")
            set(name "${CMAKE_MATCH_1}")
        endif()
    endwhile()

    set(levels "")
    set(name "${chip}")
    foreach(v KW_ARCH KW_CPU KW_EMMC_HOST)
        set(chain_${v} "")
    endforeach()
    while(NOT name STREQUAL "")
        _kw_check_level(chip "${name}" "${levels}")
        list(APPEND levels "${name}")
        set(dir "${KW_ROM_ROOT}/chips/${name}")
        foreach(v KW_ARCH KW_CPU KW_EMMC_HOST KW_CHIP_BASE)
            set(${v} "")
        endforeach()
        include("${dir}/chip.cmake")
        foreach(v KW_ARCH KW_CPU KW_EMMC_HOST)
            if(chain_${v} STREQUAL "")          # the level nearest to the chosen chip wins
                set(chain_${v} "${${v}}")
            endif()
        endforeach()
        list(APPEND includes "${dir}")
        foreach(h chip.h hooks.h start.inc)
            if(EXISTS "${dir}/${h}")
                list(APPEND headers "${dir}/${h}")
            endif()
        endforeach()
        if(EXISTS "${dir}/hooks.c")
            list(APPEND hooks "${dir}/hooks.c")
        endif()
        set(name "${KW_CHIP_BASE}")
    endwhile()

    if(NOT chain_KW_ARCH MATCHES "^(arm|riscv)$")
        message(FATAL_ERROR "kw-rom: chip \"${chip}\": KW_ARCH must be arm or riscv, not \"${chain_KW_ARCH}\"")
    endif()
    if(chain_KW_CPU STREQUAL "")
        message(FATAL_ERROR "kw-rom: chip \"${chip}\": KW_CPU is not set")
    endif()
    if(NOT chain_KW_EMMC_HOST MATCHES "^(dw|sdhci)$")
        message(FATAL_ERROR "kw-rom: chip \"${chip}\": KW_EMMC_HOST must be dw or sdhci, not \"${chain_KW_EMMC_HOST}\"")
    endif()
    string(TOUPPER "KW_EMMC_HOST_${chain_KW_EMMC_HOST}" define)

    set(sources "")
    foreach(f rom_main rom_image rom_dev rom_lib emmc_card emmc_${chain_KW_EMMC_HOST} nor stream ph_spi ph_uart)
        list(APPEND sources "${KW_ROM_ROOT}/src/${f}.c")
    endforeach()

    set(${out}_ARCH "${chain_KW_ARCH}" PARENT_SCOPE)
    set(${out}_CPU "${chain_KW_CPU}" PARENT_SCOPE)
    set(${out}_INCLUDES ${includes} "${KW_ROM_ROOT}/src" PARENT_SCOPE)
    set(${out}_DEFINES ${define} PARENT_SCOPE)
    set(${out}_C_SOURCES ${sources} ${hooks} PARENT_SCOPE)
    set(${out}_START "${KW_ROM_ROOT}/src/${chain_KW_ARCH}/start.S" PARENT_SCOPE)
    set(${out}_HEADERS ${headers} PARENT_SCOPE)
endfunction()
