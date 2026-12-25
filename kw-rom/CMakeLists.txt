# kw-rom: the whole build.
#
# With a toolchain file (cmake/toolchain/) and the name of a board (KW_BOARD, a directory of boards/) it builds the ROM:
# rom.elf, rom.map, rom.lst and, once every check has passed, rom.bin, which has exactly the size of the ROM.
# Without a toolchain file it builds the tests that run on this computer. ctest runs the tests of either build.
# CMakePresets.json names the combinations in use.
#
# What decides the bytes of a ROM is here, in cmake/, and in the directories of the SoC and the board: compiler flags, order
# of the objects, linker script. Nothing depends on the generator (Ninja, Unix Makefiles), the build directory, the
# environment or the date.
cmake_minimum_required(VERSION 3.21)
project(kw-rom NONE)
include(cmake/kw_chain.cmake)
include(cmake/kw_dts.cmake)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(KW_PYTHON "${Python3_EXECUTABLE}" -B)       # -B: the build writes nothing into the source tree
set(KW_WARNINGS -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)
enable_testing()

add_custom_target(check_names ALL
    COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/scripts/check_names.py"
    COMMENT "Checking names, includes and identities" VERBATIM)

if(NOT CMAKE_TOOLCHAIN_FILE)
    enable_language(C)
    add_subdirectory(tests)
    add_subdirectory(tests/devicetree)
    add_subdirectory(tests/tools)
    return()
endif()

find_program(KW_COMPILER_FOUND "${CMAKE_C_COMPILER}")
if(NOT KW_COMPILER_FOUND)
    if(KW_ARCH STREQUAL "riscv")
        # Not an error: the RISC-V files are a draft, and the other presets must stay usable without this compiler.
        message(WARNING "kw-rom: not built: ${CMAKE_C_COMPILER} does not exist here")
        add_custom_target(rom ALL COMMAND "${CMAKE_COMMAND}" -E echo "kw-rom: not built: no ${CMAKE_C_COMPILER}" VERBATIM)
        return()
    endif()
    message(FATAL_ERROR "kw-rom: ${CMAKE_C_COMPILER} is not in PATH")
endif()

enable_language(C ASM)
# Compilers from 2021 on; README.md says which ones are tested, scripts/toolchains.py runs them all. The RISC-V files are a draft
# without a tested compiler.
set(KW_OLDEST_GCC 10.3)
if(KW_ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_VERSION VERSION_LESS KW_OLDEST_GCC)
    message(FATAL_ERROR "kw-rom needs arm-none-eabi-gcc ${KW_OLDEST_GCC} or later, this one is ${CMAKE_C_COMPILER_VERSION}: "
        "${CMAKE_C_COMPILER}. Put the bin directory of a newer toolchain first in PATH and use a new build directory.")
endif()
kw_chain(KW "${KW_BOARD}")
set(KW_SIZE_BUDGET 8192 CACHE STRING "Most bytes the ROM may use, end record included; the ROM itself is larger")

# --- The devicetree: numbers, and the drivers of the devices that the board enables ---
kw_dts(KW "${CMAKE_CURRENT_BINARY_DIR}/gen")
message(STATUS "kw-rom: board ${KW_BOARD}, SoC ${KW_SOC}, ${KW_CPU}")      # scripts/freeze.py reads this line
kw_sources(KW_C_SOURCES KW)
set(KW_ROM_SIZE ${KW_DT_ROM_SIZE})
math(EXPR KW_ROM_LIMIT "${KW_ROM_SIZE} - 16")   # the end record takes the last 16 bytes

# --- rom.elf ---
if(KW_ARCH STREQUAL "riscv")
    set(KW_START "${PROJECT_SOURCE_DIR}/arch/riscv/kw_rv_start.S")
else()
    set(KW_START "${PROJECT_SOURCE_DIR}/arch/arm/kw_arm_start.S")
endif()

# kw_linker_script(<name> <directory of the generated files>): <name>.ld in this build directory, from rom.ld.in with the
# numbers of one tree, and the target <name>_ld that makes it
function(kw_linker_script name gen)
    set(template "${PROJECT_SOURCE_DIR}/arch/${KW_ARCH}/rom.ld.in")
    set(script "${CMAKE_CURRENT_BINARY_DIR}/${name}.ld")
    add_custom_command(OUTPUT "${script}"
        COMMAND "${CMAKE_C_COMPILER}" -E -P -x assembler-with-cpp "-I${gen}" "${template}" -o "${script}"
        DEPENDS "${template}" "${gen}/devicetree_facts.h"
        COMMENT "Preprocessing ${name}.ld" VERBATIM)
    add_custom_target("${name}_ld" DEPENDS "${script}")
endfunction()
kw_linker_script(rom "${KW_GEN}")
set(KW_LINKER_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/rom.ld")

add_executable(rom "${KW_START}" ${KW_C_SOURCES})
add_dependencies(rom rom_ld)
set_target_properties(rom PROPERTIES OUTPUT_NAME rom.elf SUFFIX "" LINK_DEPENDS "${KW_LINKER_SCRIPT}"
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(rom PRIVATE "${KW_GEN}" ${KW_INCLUDES})
# The two maps keep the paths of this computer out of rom.elf; the later one wins for the build directory.
target_compile_options(rom PRIVATE ${KW_CPU_FLAGS} -g
    "-ffile-prefix-map=${PROJECT_SOURCE_DIR}=." "-ffile-prefix-map=${PROJECT_BINARY_DIR}=build"
    # GCC before 13 does not hand these maps to the assembler, only those of the older option.
    $<$<COMPILE_LANGUAGE:ASM>:-fdebug-prefix-map=${PROJECT_SOURCE_DIR}=.>
    $<$<COMPILE_LANGUAGE:ASM>:-fdebug-prefix-map=${PROJECT_BINARY_DIR}=build>
    $<$<COMPILE_LANGUAGE:C>:-Os -ffreestanding -ffunction-sections -fdata-sections -fno-common>
    $<$<COMPILE_LANGUAGE:C>:-fno-tree-loop-distribute-patterns>     # else memcpy() becomes a call of itself
    $<$<COMPILE_LANGUAGE:C>:${KW_WARNINGS}>)
# No library, not even libgcc: a missing helper (division, 64-bit arithmetic) is a link error.
target_link_options(rom PRIVATE ${KW_CPU_FLAGS} -nostdlib -Wl,--gc-sections -Wl,--build-id=none -Wl,--fatal-warnings
    -Wl,-Map,rom.map -T rom.ld)         # both in the build directory, where the linker runs
if(KW_ARCH STREQUAL "riscv")
    target_link_options(rom PRIVATE -Wl,--no-relax)     # nothing sets gp: cmake/toolchain/riscv.cmake
endif()

# --- Listing, checks, rom.bin ---
if(KW_ARCH STREQUAL "riscv")
    set(KW_INSN_ARCH rv32)
elseif(KW_CPU MATCHES "^cortex-m0")
    set(KW_INSN_ARCH v6m)
else()
    set(KW_INSN_ARCH v7m)
endif()
set(LOCALE_C "${CMAKE_COMMAND}" -E env LC_ALL=C)
add_custom_command(OUTPUT rom.bin rom.lst BYPRODUCTS rom.raw
    COMMAND ${LOCALE_C} ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/scripts/check_size.py" rom.map --limit ${KW_ROM_LIMIT}
            --gate ${KW_SIZE_BUDGET} --budget "${PROJECT_SOURCE_DIR}/scripts/budget.txt"
    COMMAND ${LOCALE_C} ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/scripts/check_insn.py" rom.elf --arch ${KW_INSN_ARCH}
            --objdump "${CMAKE_OBJDUMP}"
    COMMAND ${LOCALE_C} "${CMAKE_OBJDUMP}" -h -d rom.elf > rom.lst
    COMMAND "${CMAKE_OBJCOPY}" -O binary --gap-fill 0xFF rom.elf rom.raw
    COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/scripts/romfix.py" rom.raw rom.bin --size ${KW_ROM_SIZE}
    DEPENDS rom scripts/check_size.py scripts/budget.txt scripts/check_insn.py scripts/romfix.py
    COMMENT "Checking rom.elf, writing rom.lst and rom.bin" VERBATIM)
add_custom_target(rom_bin ALL DEPENDS rom.bin rom.lst)

add_subdirectory(tests/emu)
add_subdirectory(tests/qemu)
add_subdirectory(tests/tools)
