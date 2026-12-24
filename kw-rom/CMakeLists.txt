# kw-rom: the whole build.
#
# With a toolchain file (cmake/arm-none-eabi.cmake, cmake/riscv.cmake) and the names of a chip and a board it builds the
# ROM: rom.elf, rom.map, rom.lst and, once every check has passed, rom.bin, which has exactly the size of the ROM.
# Without a toolchain file it builds the tests that run on this computer. ctest runs the tests of either build.
# CMakePresets.json names the combinations in use.
#
# What decides the bytes of a ROM is here, in cmake/chain.cmake and in the chip and board directories: compiler flags,
# order of the objects, linker script. Nothing depends on the generator (Ninja, Unix Makefiles), the build directory,
# the environment or the date.
cmake_minimum_required(VERSION 3.21)
project(kw-rom NONE)
include(cmake/chain.cmake)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(KW_PYTHON "${Python3_EXECUTABLE}" -B)       # -B: the build writes nothing into the source tree
set(KW_WARNINGS -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)
enable_testing()

add_custom_target(check_names ALL
    COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/tools/check_names.py"
    COMMENT "Checking names, includes and identities" VERBATIM)

if(NOT CMAKE_TOOLCHAIN_FILE)
    enable_language(C)
    add_subdirectory(tests/host)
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
kw_chain(KW "${KW_CHIP}" "${KW_BOARD}")
set(KW_ROM_SIZE_BUDGET 8192 CACHE STRING "Most bytes the ROM may use, end record included; the ROM itself is larger")

# --- Numbers of chip.h that the build needs ---
set(numbers "${CMAKE_CURRENT_BINARY_DIR}/chip_numbers.txt")
file(WRITE "${numbers}.in" "#include <chip.h>\nKW_CHIP_ROM_SIZE\n")
set(KW_CPP "${CMAKE_C_COMPILER}" -E -P -x assembler-with-cpp)
foreach(dir IN LISTS KW_INCLUDES)
    list(APPEND KW_CPP "-I${dir}")
endforeach()
execute_process(COMMAND ${KW_CPP} "${numbers}.in" OUTPUT_VARIABLE KW_ROM_SIZE COMMAND_ERROR_IS_FATAL ANY)
string(STRIP "${KW_ROM_SIZE}" KW_ROM_SIZE)
if(NOT KW_ROM_SIZE MATCHES "^(0x[0-9A-Fa-f]+|[0-9]+)$")
    message(FATAL_ERROR "kw-rom: KW_CHIP_ROM_SIZE of chip \"${KW_CHIP}\" is no plain number: ${KW_ROM_SIZE}")
endif()
math(EXPR KW_ROM_LIMIT "${KW_ROM_SIZE} - 16")   # the end record takes the last 16 bytes
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_HEADERS})

# --- rom.elf ---
set(KW_LINKER_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/rom.ld")
add_custom_command(OUTPUT "${KW_LINKER_SCRIPT}"
    COMMAND ${KW_CPP} "${PROJECT_SOURCE_DIR}/src/${KW_ARCH}/rom.ld" -o "${KW_LINKER_SCRIPT}"
    DEPENDS "src/${KW_ARCH}/rom.ld" ${KW_HEADERS}
    COMMENT "Preprocessing rom.ld" VERBATIM)
add_custom_target(rom_ld DEPENDS "${KW_LINKER_SCRIPT}")

add_executable(rom "${KW_START}" ${KW_C_SOURCES})
add_dependencies(rom rom_ld)
set_target_properties(rom PROPERTIES OUTPUT_NAME rom.elf SUFFIX "" LINK_DEPENDS "${KW_LINKER_SCRIPT}"
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(rom PRIVATE ${KW_INCLUDES})
target_compile_definitions(rom PRIVATE $<$<COMPILE_LANGUAGE:C>:${KW_DEFINES}>)
# The two maps keep the paths of this computer out of rom.elf; the later one wins for the build directory.
target_compile_options(rom PRIVATE ${KW_CPU_FLAGS} -g
    "-ffile-prefix-map=${PROJECT_SOURCE_DIR}=." "-ffile-prefix-map=${PROJECT_BINARY_DIR}=build"
    $<$<COMPILE_LANGUAGE:C>:-Os -ffreestanding -ffunction-sections -fdata-sections -fno-common>
    $<$<COMPILE_LANGUAGE:C>:-fno-tree-loop-distribute-patterns>     # else memcpy() becomes a call of itself
    $<$<COMPILE_LANGUAGE:C>:${KW_WARNINGS}>)
# No library, not even libgcc: a missing helper (division, 64-bit arithmetic) is a link error.
target_link_options(rom PRIVATE ${KW_CPU_FLAGS} -nostdlib -Wl,--gc-sections -Wl,--build-id=none -Wl,--fatal-warnings
    -Wl,-Map,rom.map -T rom.ld)         # both in the build directory, where the linker runs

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
    COMMAND ${LOCALE_C} ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/tools/check_size.py" rom.map --limit ${KW_ROM_LIMIT}
            --gate ${KW_ROM_SIZE_BUDGET} --budget "${PROJECT_SOURCE_DIR}/tools/budget.txt"
    COMMAND ${LOCALE_C} ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/tools/check_insn.py" rom.elf --arch ${KW_INSN_ARCH}
            --objdump "${CMAKE_OBJDUMP}"
    COMMAND ${LOCALE_C} "${CMAKE_OBJDUMP}" -h -d rom.elf > rom.lst
    COMMAND "${CMAKE_OBJCOPY}" -O binary --gap-fill 0xFF rom.elf rom.raw
    COMMAND ${KW_PYTHON} "${PROJECT_SOURCE_DIR}/tools/romfix.py" rom.raw rom.bin --size ${KW_ROM_SIZE}
    DEPENDS rom tools/check_size.py tools/budget.txt tools/check_insn.py tools/romfix.py
    COMMENT "Checking rom.elf, writing rom.lst and rom.bin" VERBATIM)
add_custom_target(rom_bin ALL DEPENDS rom.bin rom.lst)

add_subdirectory(tests/sim)
add_subdirectory(tests/tools)
