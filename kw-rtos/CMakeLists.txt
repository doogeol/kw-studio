# kw-rtos build. One build tree = one board = one CPU = one toolchain.
#
#   cmake -S . -B build/host -G Ninja                       board "sim": the host tests
#   cmake --build build/host --target check                 build and run them
#   cmake -S . -B build/ref_m3 -G Ninja -DKW_BOARD=ref_m3   images and modules of a board
#   python3 scripts/kwbuild.py --boards all                 every board, one table
#
# The host tree also has targets that drive the trees of the boards (cmake/nested.cmake).

cmake_minimum_required(VERSION 3.21)

if(CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
  message(FATAL_ERROR
    "Build outside the source tree: cmake -S . -B build/host\n"
    "CMake has already left CMakeCache.txt and CMakeFiles/ here: delete them.")
endif()

set(KW_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(KW_BOARD sim CACHE STRING "Board to build for (a directory under boards/)")
set(KW_CPU "" CACHE STRING "CPU kind of include/kw/cpu_kind.h; empty: the board's default")
option(KW_ALLOW_PLACEHOLDER "Build for boards that describe TEMPORARY placeholder hardware" ON)
include(cmake/python.cmake)          # KW_PYTHON
include(cmake/fixed_setting.cmake)
kw_fixed_setting(KW_BOARD CHECK_ONLY)

# Read before project(), because project() is what looks for the compiler:
# board and its bases -> SoC and its bases -> CPU kind -> architecture, flags, toolchain file.
include(cmake/profile/small.cmake)   # KW_PROFILE_SMALL
include(cmake/profile/test.cmake)    # KW_PROFILE_TEST
include(cmake/kw_chain.cmake)
kw_read_chain(board BOARD "${KW_BOARD}")
kw_read_chain(soc SOC "${KW_SOC}")
kw_chain_check()                     # KW_CHAIN_USES
set(kw_cpu "$CACHE{KW_CPU}")
if(kw_cpu STREQUAL "")
  set(kw_cpu ${KW_CPU_DEFAULT})
elseif(NOT kw_cpu STREQUAL KW_CPU_DEFAULT AND NOT kw_cpu IN_LIST KW_CPU_CHOICES)
  message(FATAL_ERROR "Board ${KW_BOARD} is built for ${KW_CPU_DEFAULT} ${KW_CPU_CHOICES}, not for '${kw_cpu}'")
endif()
include(cmake/kw_cpu.cmake)
kw_cpu_select(${kw_cpu})
kw_fixed_setting(KW_CPU CHECK_ONLY)
# CMake takes a CMAKE_TOOLCHAIN_FILE of the shell as if it were given with -D: that one is for other projects.
if("${CMAKE_TOOLCHAIN_FILE}" STREQUAL "$ENV{CMAKE_TOOLCHAIN_FILE}")
  unset(CMAKE_TOOLCHAIN_FILE CACHE)
  unset(CMAKE_TOOLCHAIN_FILE)
endif()
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  set(CMAKE_TOOLCHAIN_FILE ${KW_ROOT}/cmake/toolchain/${KW_TOOLCHAIN}.cmake)
  # project() reads it, too, but after an error in there (no compiler) it goes
  # on to complain about the build program.
  include(${CMAKE_TOOLCHAIN_FILE})
endif()

# Every optimisation, debug and link flag is written in this tree: CMake must not add CFLAGS and LDFLAGS
# of the shell, nor the flags of CMAKE_BUILD_TYPE. An explicit -DCMAKE_C_FLAGS=... is taken over below.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{LDFLAGS})
project(kw_rtos LANGUAGES C ASM)
foreach(lang C ASM)
  foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_${lang}_FLAGS_${config} "")
  endforeach()
endforeach()
get_property(kw_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(kw_multi)
  message(FATAL_ERROR "kw-rtos needs a single-configuration generator: Ninja or Unix Makefiles")
endif()

# Flags given by hand. A KW_CFG_ option among them would reach the compiler but not the probe,
# the linker script, cflags.txt, the export step and the module SDK: refused. The other words become
# part of the flags of every set (kw_add_objects), and CMake must not add them a second time.
foreach(lang C ASM)
  if("${CMAKE_${lang}_FLAGS}" MATCHES "KW_CFG_")
    message(FATAL_ERROR "CMAKE_${lang}_FLAGS sets a KW_CFG_ option. Write -DKW_CFG_X=v or "
                        "-D<image>_KW_CFG_X=v instead (cmake -LH lists the options).")
  endif()
endforeach()
if(NOT "${CMAKE_ASM_FLAGS}" STREQUAL "" AND NOT "${CMAKE_ASM_FLAGS}" STREQUAL "${CMAKE_C_FLAGS}")
  message(FATAL_ERROR "CMAKE_ASM_FLAGS is not used: CMAKE_C_FLAGS holds the extra flags for C and assembly")
endif()
separate_arguments(KW_USER_FLAGS NATIVE_COMMAND "${CMAKE_C_FLAGS}")
set(CMAKE_C_FLAGS "")
set(CMAKE_ASM_FLAGS "")

kw_fixed_setting(KW_BOARD)
kw_fixed_setting(KW_CPU)
kw_cpu_check()
list(JOIN KW_BOARD_CHAIN " <- " kw_boards)
list(JOIN KW_SOC_CHAIN " <- " kw_socs)
message(STATUS "kw-rtos: board ${kw_boards}, SoC ${kw_socs}, CPU ${KW_CPU}")

enable_testing()
include(cmake/component.cmake)
include(cmake/kw_config.cmake)
# Bindings beside dts/bindings: those of the trees outside and, for the host tests, those of the tests.
set(KW_EXTRA_BINDINGS)
foreach(kw_dir ${KW_EXTRA_ROOTS})
  file(GLOB kw_files CONFIGURE_DEPENDS ${kw_dir}/dts/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
endforeach()
if(KW_ARCH STREQUAL "sim")
  file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/drivers/*/bindings ${KW_ROOT}/tests/subsys/*/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
elseif("emu_m0" IN_LIST KW_SOC_CHAIN)
  file(GLOB kw_files CONFIGURE_DEPENDS ${KW_ROOT}/tests/target/paths/bindings)
  list(APPEND KW_EXTRA_BINDINGS ${kw_files})
elseif("mps2" IN_LIST KW_SOC_CHAIN)
  list(APPEND KW_EXTRA_BINDINGS ${KW_ROOT}/tests/target/qemu/bindings)
endif()
include(cmake/kw_dts.cmake)
include(cmake/kw_image.cmake)
kw_chain_watch()                     # a file of a chain that appears, leaves or changes
kw_declare_options()

# Components first, then what is built from them.
add_subdirectory(arch/${KW_ARCH})
add_subdirectory(arch/common)
kw_chain_sources(SOC kw_files)
kw_component(soc SOURCES ${kw_files})
kw_chain_sources(BOARD kw_files)
kw_component(board SOURCES ${kw_files})
add_subdirectory(lib)
add_subdirectory(kernel)
add_subdirectory(subsys)
include(cmake/littlefs.cmake)

if(KW_ARCH STREQUAL "sim")
  include(cmake/kw_test.cmake)
  add_subdirectory(tests)
  include(cmake/nested.cmake)        # targets that build the trees of the boards
else()
  include(cmake/cross.cmake)
  include(cmake/module.cmake)
  include(cmake/kw_posix.cmake)
  include(cmake/module_v1.cmake)
  add_subdirectory(samples)
  if("emu_m0" IN_LIST KW_SOC_CHAIN)
    add_subdirectory(tests/target)   # test firmware that runs on scripts/kwemu
  endif()
  if("mps2" IN_LIST KW_SOC_CHAIN)
    add_subdirectory(tests/target/qemu)
  endif()
endif()
add_subdirectory(tests/build)        # compile-only sets of configurations that broke before

kw_finish()
