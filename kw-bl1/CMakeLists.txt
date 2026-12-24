# kw-bl1: the second boot stage. One file describes the whole build.
#
# With a cross toolchain file (cmake/arm-none-eabi.cmake, cmake/riscv.cmake) it builds BL1 for one chip and one board:
#   bl1.elf, bl1.map, bl1.lst    linked image, linker map, listing
#   bl1.bin, bl1.img             the bare bytes, and the file for slot 1 and slot 2; written only after every check passed
# Without one it builds and runs the tests of the build machine.
cmake_minimum_required(VERSION 3.21)
project(kw_bl1 NONE)

set(KW_CHIP kwc1 CACHE STRING "chip: a directory of chips/")
set(KW_BOARD kwb1 CACHE STRING "board: a directory of boards/")
set(KW_BL1_SIZE_BUDGET 8192 CACHE STRING "largest image in bytes, code and constants and data")
set(KW_BL1_PACK_ARGS "" CACHE STRING "more arguments for tools/bl1img.py pack, e.g. --min-rom 2;--stamp 7")

if(CMAKE_SYSTEM_NAME STREQUAL "Generic" AND NOT KW_CROSS_GCC)
  message(STATUS "not built: no ${KW_CROSS_NAME} on this machine")
  add_custom_target(not_built ALL COMMAND ${CMAKE_COMMAND} -E echo "not built: no ${KW_CROSS_NAME} on this machine")
  return()
endif()

enable_language(C)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(KW_PYTHON ${Python3_EXECUTABLE} -B)         # -B: no __pycache__ in the source tree
include(cmake/chain.cmake)
enable_testing()

# Sources of BL1 without the entry code, the controller drivers that a chip names in its chip.cmake (eMMC host, SPI, UART:
# <config>_DRIVERS) and the chip's own files. The host tests compile the same list.
set(KW_BL1_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(KW_BL1_COMMON src/bl1_main.c src/bl1_image.c src/bl1_dev.c src/bl1_lib.c src/emmc_card.c src/nor.c src/stream.c)
list(TRANSFORM KW_BL1_COMMON PREPEND ${KW_BL1_DIR}/)
set(KW_WARNINGS -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)

# Rules of the sources: names, includes, storage commands. Cheap, so it runs in every build.
add_custom_target(check_names ALL COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tools/check_names.py VERBATIM)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  add_subdirectory(tests/tools)
  add_subdirectory(tests/host)
  return()
endif()

# ---- BL1 for one chip and one board ----
enable_language(ASM)
kw_config(KW ${KW_CHIP} ${KW_BOARD})

# kw_compile_flags(<target> <prefix>): the fixed flags of BL1 and the configuration that kw_config() left under <prefix>.
function(kw_compile_flags target prefix)
  if(${prefix}_ARCH STREQUAL "arm")
    set(cpu -mcpu=${${prefix}_CPU} -mthumb -mfloat-abi=soft)
  else()                                        # gp is never set up: nothing may be addressed through it
    set(cpu -march=${${prefix}_CPU} -mabi=ilp32 -msmall-data-limit=0 -mno-relax)
  endif()
  string(TOUPPER ${${prefix}_EMMC_HOST} host)
  target_include_directories(${target} PRIVATE ${${prefix}_INCLUDES} ${KW_BL1_DIR}/src)
  target_compile_definitions(${target} PRIVATE KW_EMMC_HOST_${host}=1)
  target_compile_options(${target} PRIVATE ${cpu}
    $<$<COMPILE_LANGUAGE:C>:-std=c11 -Os -ffreestanding -ffunction-sections -fdata-sections
      -fno-tree-loop-distribute-patterns -fno-common ${KW_WARNINGS}>)
  set(KW_CPU_FLAGS ${cpu} PARENT_SCOPE)
endfunction()

add_executable(bl1 src/${KW_ARCH}/start.S ${KW_BL1_COMMON} ${KW_DRIVERS} ${KW_SOURCES})
kw_compile_flags(bl1 KW)
set_target_properties(bl1 PROPERTIES SUFFIX .elf)
add_dependencies(bl1 check_names)

list(TRANSFORM KW_INCLUDES PREPEND -I OUTPUT_VARIABLE KW_INCLUDE_FLAGS)
set(KW_CPP ${CMAKE_C_COMPILER} ${KW_CPU_FLAGS} -E -P -x c ${KW_INCLUDE_FLAGS} -I${KW_BL1_DIR}/src)

# The linker script with the numbers of the chip.
add_custom_command(OUTPUT bl1.ld
  COMMAND ${KW_CPP} -MD -MT bl1.ld -MF bl1.ld.d ${KW_BL1_DIR}/src/${KW_ARCH}/bl1.ld -o bl1.ld
  DEPENDS src/${KW_ARCH}/bl1.ld DEPFILE bl1.ld.d VERBATIM)
add_custom_target(bl1_ld DEPENDS bl1.ld)
add_dependencies(bl1 bl1_ld)
set_target_properties(bl1 PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/bl1.ld)
# The loader area holds code and data that is written, so its segment is writable and executable on purpose.
target_link_options(bl1 PRIVATE ${KW_CPU_FLAGS} -nostdlib -T ${CMAKE_CURRENT_BINARY_DIR}/bl1.ld -Wl,--gc-sections
  -Wl,--build-id=none -Wl,--no-warn-rwx-segments -Wl,--fatal-warnings -Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/bl1.map)
if(KW_ARCH STREQUAL "riscv")
  target_link_options(bl1 PRIVATE -Wl,-melf32lriscv -Wl,--no-relax)
endif()
# A new bl1.elf makes the old image worthless: if a check of it fails, no bl1.img stays behind.
add_custom_command(TARGET bl1 POST_BUILD COMMAND ${CMAKE_COMMAND} -E rm -f bl1.bin bl1.img bl1.checked VERBATIM)

# Checks of the linked image: size against the budget of every part, instructions BL1 must not contain.
if(KW_ARCH STREQUAL "riscv")
  set(KW_INSN rv32)
elseif(KW_CPU MATCHES "^cortex-m0")
  set(KW_INSN v6m)
else()
  set(KW_INSN v7m)
endif()
add_custom_command(OUTPUT bl1.checked
  COMMAND ${CMAKE_COMMAND} -E rm -f bl1.bin bl1.img
  COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tools/check_size.py bl1.map --gate ${KW_BL1_SIZE_BUDGET}
          --budget ${KW_BL1_DIR}/tools/budget.txt
  COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tools/check_insn.py $<TARGET_FILE:bl1> --arch ${KW_INSN}
  COMMAND ${CMAKE_COMMAND} -E touch bl1.checked
  DEPENDS bl1 tools/check_size.py tools/budget.txt tools/check_insn.py tools/bl1img.py VERBATIM)

# The packed image. Its header comes from chip.h and board.h, expanded by the compiler, never from a second list.
add_custom_command(OUTPUT imgargs.txt
  COMMAND ${KW_CPP} -MD -MT imgargs.txt -MF imgargs.d ${KW_BL1_DIR}/tools/imgargs.in -o imgargs.txt
  DEPENDS tools/imgargs.in DEPFILE imgargs.d VERBATIM)
add_custom_command(OUTPUT bl1.img bl1.bin bl1.lst
  COMMAND ${KW_CROSS_OBJCOPY} -O binary $<TARGET_FILE:bl1> bl1.bin
  COMMAND ${KW_CROSS_OBJDUMP} -d -t $<TARGET_FILE:bl1> > bl1.lst
  COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/tools/bl1img.py pack $<TARGET_FILE:bl1> -o bl1.img @imgargs.txt ${KW_BL1_PACK_ARGS}
  DEPENDS bl1 bl1.checked imgargs.txt tools/bl1img.py VERBATIM)
add_custom_target(image ALL DEPENDS bl1.img)

add_subdirectory(tests/tools)
add_subdirectory(tests/sim)
